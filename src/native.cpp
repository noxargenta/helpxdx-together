#include "game.hpp"
#include "diagnostics.hpp"
#include "readiness.hpp"

#include <array>
#include <atomic>

namespace together::mhw {
namespace {
using Byte = std::uint8_t;
using Toggle = void (*)(Address, bool);
using JoinCallback = void (*)(void*, bool, Byte);
using Subscribe = bool (*)(Address, void*, JoinCallback);
NativeFailure failure{};

struct Block {
    NativeFailure detail{};
    const char* reason{};
    explicit operator bool() const { return reason != nullptr; }
};

bool reject(NativeFailure detail) {
    failure = detail;
    return false;
}

struct Selection {
    // Only used synchronously by the read-only uGUIQuestSelect eligibility routines.
    alignas(16) std::array<Byte, 0x126D0> ui{};
    alignas(16) std::array<Byte, 0x190> decoded{};
    alignas(16) std::array<Byte, 0x50> investigation{};
    alignas(16) std::array<Byte, 0x30> expedition{};
    Address def{};
    int category{};
    bool reading{};
    Address screen() const { return reinterpret_cast<Address>(ui.data()); }
    Address data() const { return reinterpret_cast<Address>(decoded.data()); }
};
Selection row;

struct Edges {
    unsigned depart{}, cancel{}, select{};
    bool operator==(const Edges&) const = default;
};
Edges events() { return {departureEvents.load(), cancelEvents.load(), manualSelections.load()}; }

struct State {
    QuestUi ui{};
    Edges edges{};
    int questState{}, netState{}, phase{}, approvalState{-1}, selection{-1}, substep{-1};
    unsigned selectionFlags{}, selectedQuest{}, category{}, joinKind{}, campSelected{};
    unsigned zone{}, mode{}, kind{}, page{}, mask{}, special{}, handled{}, request{}, rescue{}, flag{};
    Address screen{};
    bool room{}, same{}, number{}, selected{}, callback{};
    bool operator==(const State&) const = default;
};

State inspectState(Hunt hunt, Address net, Address q) {
    State s{};
    s.edges = events();
    s.ui = observeQuestUi(singleton(gui));
    if (const auto a = singleton(area)) s.zone = at<unsigned>(a, 0xD328);
    if (q) {
        s.questState = at<int>(q, 0x54);
        s.number = hunt.valid() && currentNumber(q) == hunt.number;
        s.selected = at<int>(q, 0x12FF0) != -1;
        s.special = at<unsigned>(q, 0x131FC);
        s.flag = at<Byte>(q, 0xAE3B);
    }
    if (net) {
        s.room = inSession(net, 0);
        s.same = hunt.valid() && s.room && at<Id>(net, 0x53748) == hunt.room;
        s.netState = at<int>(net, 0x53388);
        s.phase = at<int>(net, 0x583798);
        s.handled = at<Byte>(net, 0x5837C9);
        s.request = at<Byte>(net, 0x5837A2);
        s.rescue = at<Byte>(net, 0x549D5);
        if ((features.host || features.follow) && s.same && s.number && s.questState == 1 && inTown())
            s.approvalState = fn<Byte (*)(Address)>(approval)(q);
    }
    if (const auto ui = selectionScreen(singleton(gui))) {
        s.screen = ui;
        s.selection = at<int>(ui, 0x28F0);
        s.substep = at<int>(ui, 0x366C);
        s.callback = at<Address>(ui, 0x2980) != 0;
        s.mode = at<unsigned>(ui, 0x290C);
        s.kind = at<unsigned>(ui, 0x2918);
        s.page = at<unsigned>(ui, 0x291C);
        s.mask = at<unsigned>(ui, 0x2298);
        s.selectionFlags = at<std::uint16_t>(ui, 0x35A8);
        s.selectedQuest = at<unsigned>(ui, 0x292C) == hunt.number && hunt.valid();
        s.category = at<unsigned>(ui, 0x2920);
        s.joinKind = at<unsigned>(ui, 0x2914);
        s.campSelected = at<int>(ui, 0x35B0) >= 0;
    }
    return s;
}

void writeState(Hunt hunt, const State& s, const char* origin, Ms elapsed) {
    const auto& p = s.ui.prepare;
    const auto& w = s.ui.select;
    logHunt(hunt, "local state source=%s elapsed_ms=%llu area=%u quest_state=%d number_match=%d row=%d "
            "quest_room=%d room_match=%d net_state=%d approval=%d phase=%d rescue=%u request=%u queued=%u "
            "quest_flag=%u special=%u depart_events=%u cancel_events=%u selections=%u",
            origin, elapsed, s.zone, s.questState, s.number, s.selected, s.room, s.same, s.netState,
            s.approvalState, s.phase, s.rescue, s.request, s.handled, s.flag, s.special,
            s.edges.depart, s.edges.cancel, s.edges.select);
    logHunt(hunt, "quest UI source=%s elapsed_ms=%llu valid=%d prepare=%X/%X/%X prepare_rows=%u instances=%u "
            "active=%u select=%X/%X/%X select_rows=%u select_instances=%u bound=%d state=%d step=%d "
            "parent_callback=%d mode=%u kind=%u page=%u mask=%X result_flags=%X selection_match=%u "
            "category=%u join_kind=%u option_selected=%u",
            origin, elapsed, s.ui.valid, p.flags, p.param, p.rno, p.rows, p.instances, p.active,
            w.flags, w.param, w.rno, w.rows, w.instances, s.screen != 0, s.selection, s.substep,
            s.callback, s.mode, s.kind, s.page, s.mask, s.selectionFlags, s.selectedQuest,
            s.category, s.joinKind, s.campSelected);
}

struct Trace {
    State previous{};
    Ms last{};
    void sample(Hunt hunt, const State& s, const char* source, Ms now, Ms start) {
        if (!verboseTraceEnabled()) return;
        const auto age = now - start;
        const Ms interval = age < 15000 ? 2000 : age < 60000 ? 10000 : 30000;
        if (last && now - last < interval && (s == previous ||
            (now - last < 150 && s.edges == previous.edges && s.substep == previous.substep &&
             s.ui.prepare == previous.ui.prepare))) return;
        writeState(hunt, s, source, age);
        last = now;
        previous = s;
    }
};

struct Local {
    Hunt hunt{};
    Party party{};
    Address net{}, q{}, hunter{}, manager{}, screen{};
    unsigned zone{};
    int index{}, category{};
    Resident resident{};
    Edges edges{};
    Ms time{}, connected{}, visible{}, lastSample{}, lastWatch{}, cancelAt{}, lastGuard{};
    unsigned samples{}, calls{};
    int next{};
    bool blocked{}, confirmed{}, cancelAllowed{};
    bool sawRoom{}, sawPanel{}, changedTarget{}, dirtyStart{}, delayed{}, resetSent{}, resetHint{};
    Ms stalledSince{};
    unsigned stalledSamples{};
    Block guard{};
    Ms completionStart{};
    Address candidate{};
    Ms candidateSince{}, candidateLast{};
    unsigned candidateSamples{};
    Trace trace{};
} local;

struct HostTrace {
    Hunt hunt{};
    Ms began{}, lastCheck{};
    Trace trace{};
} hostTrace;

// Remember only a request we actually submitted. Never infer ownership
// from the game's general network state or clear its network flags.
struct Residue {
    Hunt hunt{};
    Party party{};
    Address net{}, q{}, hunter{};
    Ms since{};
    bool logged{};
} residue;

bool requestMatches(Address net, Hunt hunt) {
    return net && hunt.valid() && at<Id>(net, 0x53758) == hunt.room &&
           at<Byte>(net, 0x549D5) && at<Byte>(net, 0x5837A2) && at<Byte>(net, 0x5837C9);
}

void watchResidue(Ms now) {
    residue = {local.hunt, local.party, local.net, local.q, local.hunter, now};
}

Address hunterNow() {
    const auto pl = singleton(player);
    return pl ? at<Address>(pl, 0x50) : 0;
}

Block ownerChange(Address net, Address q, Party party) {
    if (!net || !q || net != local.net || q != local.q || hunterNow() != local.hunter ||
        singleton(gui) != local.manager) return {NativeFailure::ContextChanged, "context_changed"};
    if (!inTown() || at<unsigned>(singleton(area), 0xD328) != local.zone) return {NativeFailure::AreaChanged, "area_changed"};
    if (!inSession(net, 1) || party != local.party || at<Id>(net, 0x54228) != party.hall)
        return {NativeFailure::HallChanged, "hall_changed"};
    const auto edge = events();
    if (edge.depart != local.edges.depart) return {NativeFailure::Departed, "departure_observed"};
    if (edge.cancel != local.edges.cancel) return {NativeFailure::Cancelled, "cancellation_observed"};
    if (edge.select != local.edges.select) return {NativeFailure::ManualSelection, "manual_selection"};
    if (at<unsigned>(q, 0x54) != 1) return {NativeFailure::QuestStateChanged, "quest_state_changed"};
    if (currentNumber(q) != local.hunt.number || at<int>(q, 0x12FF0) != local.index)
        return {NativeFailure::SelectionChanged, "selection_changed"};
    if (local.connected && (!inSession(net, 0) || at<Id>(net, 0x53748) != local.hunt.room))
        return {NativeFailure::DifferentRoom, "room_changed"};
    return {};
}

struct Pending {
    // One signed value keeps the result and raw callback code consistent.
    // Zero means no callback, the sign is acceptance, magnitude is code + 1.
    // Keep the listener context unique across consecutive requests. A delayed
    // invocation of a removed listener writes only to its own result slot.
    std::array<std::atomic<int>, 1024> slots{};
    unsigned cursor{};
    std::atomic<int>& outcome() { return slots[cursor % slots.size()]; }
    int loggedOutcome{};
    bool detached{};
    int lastApproval{-2};
    int lastPhase{};
    Ms lastReport{};
    Address net{};
    Address q{};
    Hunt hunt{};
    Ms time{};
} pending;

void joined(void* context, bool accepted, Byte code) {
    if (!context) return;
    auto& value = *static_cast<std::atomic<int>*>(context);
    // A later negative callback cannot undo positive evidence.
    if (accepted) value.store(code + 1);
    else {
        int empty = 0;
        value.compare_exchange_strong(empty, -(code + 1));
    }
}

void reportCallback(Ms now) {
    const int outcome = pending.outcome().load();
    if (!outcome || outcome == pending.loggedOutcome) return;
    pending.loggedOutcome = outcome;
    logHunt(pending.hunt, "native join callback accepted=%d code=%d elapsed_ms=%llu",
            outcome > 0, (outcome > 0 ? outcome : -outcome) - 1,
            static_cast<unsigned long long>(now - pending.time));
}

void detachCallback(Address net) {
    if (pending.net && net == pending.net && !pending.detached) {
        fn<Subscribe>(removeCallback)(net, &pending.outcome(), &joined);
        pending.detached = true;
    }
}

void release(Address net) {
    detachCallback(net);
    reportCallback(tickMs());
    pending.detached = false;
    pending.net = 0;
    pending.q = 0;
    pending.hunt = {};
    pending.lastReport = 0;
    pending.lastPhase = 0;
    pending.time = 0;
}

int readCategory(unsigned number) noexcept {
    __try {
        return fn<int (*)(std::uint32_t, int)>(questCategory)(number, 0);
    } __except (onFault(GetExceptionCode())) {
        log("quest category fault", GetExceptionCode());
        return -1;
    }
}

bool checkSelection(Address q, Hunt hunt, const QuestRecord& record) {
    const auto screen = row.screen();
    const auto data = row.data();
    const auto number = record.number();
    const auto type = readCategory(number);
    if (type < 0 || type > 12) {
        logHunt(hunt, "eligibility - unknown category=%d", type);
        return reject(NativeFailure::CategoryUnknown);
    }
    row.category = type;
    row.ui.fill(0);
    row.decoded.fill(0);
    fn<Address (*)(Address)>(initRecord)(data);
    fn<void (*)(Address, const QuestRecord*)>(unpackRecord)(data, &record);
    if (at<std::uint32_t>(data, 0x110) != number || at<Id>(data, 0x120) != record.start() ||
        at<Byte>(data, 0x17C) != record.capacity()) {
        logHunt(hunt, "eligibility - native record mismatch");
        return reject(NativeFailure::RecordMismatch);
    }
    set(screen, 0x2914, 1);
    set(screen, 0x2918, 1);
    set(screen, 0x291C, 2);
    set(screen, 0x2920, type);
    set(screen, 0x292C, number);
    set(screen, 0x2944, 0x2CA);
    set(screen, 0x2990, data);
    set(screen, 0x33C0, number);
    set(screen, 0x35B0, -1);
    using CheckQuest = int (*)(Address, unsigned, int, Address, Address, std::uint16_t, int);
    std::uint16_t rank = 0;
    Address investigation = 0;
    row.def = 0;
    if (type == 2) {
        // The game stores an investigation as 30000 + its two-digit index.
        if (number < 30000 || number >= 30100 ||
            !fn<Address (*)(Address, unsigned)>(getDefinition)(q, 30000)) {
            logHunt(hunt, "eligibility - investigation definition unavailable");
            return reject(NativeFailure::InvestigationMissing);
        }
        investigation = reinterpret_cast<Address>(row.investigation.data());
        fn<Address (*)(Address)>(investigationInit)(investigation);
        if (!fn<bool (*)(Address, int, Address)>(investigationFill)(screen, 0, investigation) ||
            at<std::uint32_t>(investigation, 8) != number) {
            logHunt(hunt, "eligibility - investigation record mismatch");
            return reject(NativeFailure::InvestigationMismatch);
        }
    } else {
        if (type != 4 && type != 9) {
            row.def = fn<Address (*)(Address, unsigned)>(getDefinition)(q, number);
            if (!row.def || at<std::uint32_t>(row.def, 0x30) != number) {
                logHunt(hunt, "eligibility - local quest definition unavailable");
                return reject(NativeFailure::DefinitionMissing);
            }
        }
        rank = fn<std::uint16_t (*)(unsigned)>(questRank)(number);
        set(screen, 0x3418, rank);
    }
    int err = fn<CheckQuest>(canJoin)(screen, number, 0, row.def, investigation, rank, 0);
    if (err) {
        logHunt(hunt, "native quest eligibility rejected code=0x%08X category=%d rank=%u",
                static_cast<unsigned>(err), type, static_cast<unsigned>(rank));
        return reject(NativeFailure::EligibilityRejected);
    }
    return true;
}

bool selectQuest(Address q, unsigned number) {
    if (row.category == 2) {
        const auto questId = fn<int (*)(unsigned)>(investigationId)(number);
        fn<void (*)(Address, int, void*, bool)>(investigationAccept)(
            q, questId, row.investigation.data(), false);
    } else if (row.category == 4 || row.category == 9) {
        if (row.category == 9) {
            const auto e = reinterpret_cast<Address>(row.expedition.data());
            row.expedition.fill(0);
            set(e, 0, base + 0x32257E0);
            set(e, 0x1C, -1);
            row.reading = true;
            bool ok{};
            __try { ok = fn<bool (*)(Address, int, Address)>(expeditionFill)(row.screen(), 0, e); }
            __finally { row.reading = false; }
            if (!ok) return false;
        }
        fn<void (*)(Address, unsigned)>(specialAccept)(q, number);
        if (row.category == 9) {
            const auto e = reinterpret_cast<Address>(row.expedition.data());
            fn<void (*)(Address, Address)>(expeditionAssign)(q + 0x13150, e);
            set<Byte>(q, 0x2A384, at<Byte>(e, 0xC) ? 3 : (at<Byte>(e, 0xB) ? 2 : 1));
        }
        set(q, 0xAE80, fn<int (*)(unsigned)>(questMap)(number));
    } else {
        fn<void (*)(Address, unsigned, bool)>(accept)(q, number, false);
    }
    return at<unsigned>(q, 0x54) == 1 && currentNumber(q) == number;
}
}

NativeFailure nativeFailure() noexcept { return failure; }

Address validationRecord(Address ui, int index) noexcept {
    return ui == row.screen() && index == 0 && row.reading ? row.data() : 0;
}

bool inSession(Address net, unsigned slot) noexcept {
    return net && fn<bool (*)(Address, unsigned)>(online)(net, slot);
}

unsigned currentNumber(Address q) noexcept {
    const auto number = at<int>(q, 0x4C);
    return number == -1 ? at<unsigned>(q, 0xAE8C) : static_cast<unsigned>(number);
}

bool inTown() noexcept {
    const auto currentArea = singleton(area);
    if (!currentArea) return false;
    switch (at<unsigned>(currentArea, 0xD328)) {
    case 301: case 302: case 303: case 305: case 306:
    case 501: case 502: case 503: case 506: return true;
    default: return false;
    }
}

Readiness readiness(Address net, Address q) noexcept {
    Readiness state;
    const auto a = singleton(area);
    state.zone = a ? at<unsigned>(a, 0xD328) : 0u;
    state.town = inTown();
    if (!net || !q || !state.town) return state;
    state.hall = inSession(net, 1);
    if (!state.hall) return state;
    state.questRoom = inSession(net, 0);
    state.questState = at<int>(q, 0x54);
    state.selected = at<int>(q, 0x4C) != -1;
    state.rowSelected = at<int>(q, 0x12FF0) != -1;
    state.special = at<int>(q, 0xAE8C) != -1;
    state.pending = pending.net != 0 || local.cancelAt != 0;
    state.questFlag = at<Byte>(q, 0xAE3B);
    state.networkState = at<int>(net, 0x53388);
    return state;
}

bool idle(Address net, Address q) noexcept {
    return readiness(net, q).ready();
}

bool standby(Address net, Address q, Hunt hunt) noexcept {
    return net && q && hunt.valid() && at<unsigned>(q, 0x54) == 1 &&
        currentNumber(q) == hunt.number && inSession(net, 0) &&
        at<Id>(net, 0x53748) == hunt.room && at<Byte>(net, 0x549D5) &&
        fn<Byte (*)(Address)>(approval)(q) == 2 && at<int>(net, 0x583798) == 1;
}

bool eligible(Address q, Hunt hunt, const QuestRecord& record) {
    failure = NativeFailure::None;
    if (!features.follow) return reject(NativeFailure::FollowUnavailable);
    row.reading = true;
    __try { return checkSelection(q, hunt, record); }
    __finally { row.reading = false; }
}

bool submit(Address net, Address q, Hunt hunt, const QuestRecord& record, const Resident& resident,
            Party party, bool& attempted) {
    attempted = false;
    failure = NativeFailure::None;
    if (!features.follow) return reject(NativeFailure::FollowUnavailable);
    const auto manager = singleton(gui);
    Block block{};
    Address screen{};
    if (!idle(net, q)) block = {NativeFailure::HunterBusy, "quest or context changed"};
    else if (record.verify(hunt) != Check::Ready) block = {NativeFailure::RoomChanged, "room changed"};
    else if (!eligible(q, hunt, record)) block = {failure, "eligibility rejected"};
    else if (!idle(net, q)) block = {NativeFailure::HunterBusy, "hunter changed during eligibility check"};
    else if (menuState(singleton(gui), nullptr, &resident) != Menu::None) block = {NativeFailure::WindowChanged, "window changed"};
    else if (manager != singleton(gui)) block = {NativeFailure::ContextChanged, "GUI manager changed"};
    else if (!(screen = selectionScreen(manager))) block = {NativeFailure::ScreenMissing, "selection screen unavailable"};
    else if (at<Address>(screen, 0x2980)) block = {NativeFailure::CallbackBusy, "selection callback occupied"};
    else if (at<int>(screen, 0x28F0) == 11) block = {NativeFailure::OriginalJoinActive, "original join active"};
    else if (at<unsigned>(q, 0x131FC) == 1) block = {NativeFailure::SavePending, "special save pending"};
    if (block) {
        logHunt(hunt, "native submit stopped - %s", block.reason);
        if (!screen) logSelection(hunt, "at_submit", findSelection(singleton(gui)));
        logLocalState(hunt, net, q, "refused", 0);
        return reject(block.detail);
    }
    if constexpr (verboseTrace) logHunt(hunt, "native submit checks passed category=%d members=%u capacity=%u",
            row.category, record.members(), record.capacity());
    ++pending.cursor;
    pending.outcome().store(0);
    if (!fn<Subscribe>(onJoined)(net, &pending.outcome(), &joined)) {
        logHunt(hunt, "native join listeners busy");
        return reject(NativeFailure::ListenerBusy);
    }
    pending.loggedOutcome = 0;
    pending.lastApproval = -2;
    pending.net = net;
    pending.q = q;
    pending.hunt = hunt;
    pending.time = tickMs();
    local = {};
    local.hunt = hunt;
    local.net = net;
    local.q = q;
    local.party = party;
    local.manager = manager;
    local.hunter = hunterNow();
    local.screen = screen;
    local.zone = at<unsigned>(singleton(area), 0xD328);
    local.category = row.category;
    local.resident = resident;
    local.edges = events();
    local.time = pending.time;
    local.dirtyStart = at<Byte>(net, 0x549D5) || at<Byte>(net, 0x5837A2) || at<Byte>(net, 0x5837C9);
    if constexpr (verboseTrace) logHunt(hunt, "join context prior_request_flags=%d observers=%d selection_kind=%u page=%u",
            local.dirtyStart, recoveryObservers, at<unsigned>(screen, 0x2918), at<unsigned>(screen, 0x291C));
    logLocalState(hunt, net, q, "pre_select", 0);
    if constexpr (verboseTrace) logHunt(hunt, "native selecting quest category=%d", row.category);
    if (!selectQuest(q, hunt.number)) {
        logHunt(hunt, "native selection did not enter standby category=%d quest_state=%d number_match=%d",
                row.category, at<int>(q, 0x54), currentNumber(q) == hunt.number);
        release(net);
        local = {};
        return reject(NativeFailure::SelectionFailed);
    }

    local.index = at<int>(q, 0x12FF0);
    if constexpr (verboseTrace) logHunt(hunt, "native selection confirmed - requesting SOS room");
    // Same SOS state and by-ID request as the nonzero room branch at 0x1B032C1.
    set<Byte>(net, 0x5837A2, 1);
    fn<Toggle>(markRescue)(net, true);
    attempted = true;
    const bool queued = fn<bool (*)(Address, unsigned, Id, bool)>(joinRoom)(net, 0, hunt.room, true);
    if (!queued) {
        const auto state = inspectState(hunt, net, q);
        const bool rollback = !ownerChange(net, q, party) && !state.room && !state.ui.prepareActive() &&
                              !state.special && pending.outcome().load() <= 0 && !local.dirtyStart;
        watchResidue(tickMs());
        release(net);
        local = {};
        if (rollback) {
            fn<Toggle>(markRescue)(net, false);
            set<Byte>(net, 0x5837A2, 0);
            fn<void (*)(Address)>(abortRequest)(q);
        }
        logHunt(hunt, "native join not queued category=%d rollback=%d", row.category, rollback);
        return reject(NativeFailure::NotQueued);
    }
    if constexpr (verboseTrace) logHunt(hunt, "native room request returned queued=1");
    set<Byte>(net, 0x5837C9, 1);
    fn<void (*)(Address)>(afterRequest)(q);
    logLocalState(hunt, net, q, "queued", tickMs() - pending.time);
    logHunt(hunt, "native SOS join queued category=%d elapsed_ms=%llu", row.category,
            static_cast<unsigned long long>(tickMs() - pending.time));
    return true;
}

bool requestPending() noexcept { return pending.net != 0; }
bool joinDelayed() noexcept { return pending.net && local.delayed && !local.connected; }

bool residualRequest(Address net, Address q, Party party, Ms now) {
    if (!residue.hunt.valid()) return false;
    const bool context = net && q && net == residue.net && q == residue.q &&
                         hunterNow() == residue.hunter && party == residue.party;
    const bool stuck = context && !inSession(net, 0) && at<Id>(net, 0x53758) == residue.hunt.room &&
                       (at<Byte>(net, 0x5837A2) || at<Byte>(net, 0x5837C9) || at<Byte>(net, 0x549D5));
    if (!residue.logged || !stuck) {
        logHunt(residue.hunt, "request residue context=%d matching_flags=%d elapsed_ms=%llu",
                context, stuck, now - residue.since);
        residue.logged = true;
        if (!stuck) residue = {};
    }
    return stuck && residue.hunt.valid();
}

void logLocalState(Hunt hunt, Address net, Address q, const char* origin, Ms elapsed) {
    if (!verboseTraceEnabled()) return;
    if (std::string_view(origin) == "status") {
        logHunt(hunt, "recovery delayed=%d pending=%d stalled_samples=%u saw_room=%d saw_panel=%d "
                "changed_target=%d prior_flags=%d observers=%d residual=%d reset_pending=%d",
                joinDelayed(), requestPending(), local.stalledSamples, local.sawRoom, local.sawPanel,
                local.changedTarget, local.dirtyStart, recoveryObservers, residue.hunt.valid(), local.resetSent);
        if (hunt.valid() && hunt == local.hunt) {
            const auto now = tickMs();
            elapsed = now - local.time;
            logHunt(hunt, "status follow network_confirmed=%d panel_confirmed=%d calls=%u next=%d "
                    "guard=%s cancel_pending=%d elapsed_ms=%llu", local.connected != 0, local.confirmed,
                    local.calls, local.next, local.guard ? local.guard.reason : "none", local.cancelAt != 0, elapsed);
        } else if (hunt.valid() && hunt == hostTrace.hunt) elapsed = tickMs() - hostTrace.began;
    }
    writeState(hunt, inspectState(hunt, net, q), origin, elapsed);
}

void observeHost(Hunt hunt, Address net, Address q, Ms now) {
    if (hunt.valid() && hostTrace.hunt != hunt)
        hostTrace = {hunt, now};
    if (!hostTrace.hunt.valid() || now - hostTrace.lastCheck < 100) return;
    hostTrace.lastCheck = now;
    const auto current = hostTrace.hunt;
    const auto state = inspectState(current, net, q);
    hostTrace.trace.sample(current, state, "leader", now, hostTrace.began);
    if (state.questState != 1 || !state.number || !inTown() || !inSession(net, 1) ||
        (!hunt.valid() && !state.same) || now - hostTrace.began >= 300000) {
        if constexpr (verboseTrace) logHunt(current, "host local observation ended elapsed_ms=%llu", now - hostTrace.began);
        hostTrace = {};
    }
}

Hunt followHunt() noexcept { return local.hunt.valid() ? local.hunt : hostTrace.hunt; }

void stopTracking(Address net) {
    if (pending.net) release(net);
    local = {};
    hostTrace = {};
    residue = {};
}

namespace {
constexpr Ms panelTimeout = 10000;
constexpr Ms completionGrace = 1000;
constexpr Ms watchLimit = 300000;

// Enter the original post-approval routine on the registered quest selection
// instance. Its branch 2 distinguishes posted investigations from SOS. Bind
// only scalar selection inputs for this synchronous call. No list, UI flags,
// parent callbacks, persistent object pointers or save fields are fabricated.
int advanceOriginal(Address ui, int phase) {
    constexpr unsigned offsets[]{0x290C, 0x2914, 0x2918, 0x291C, 0x2920, 0x292C, 0x366C};
    const unsigned args[]{0, 1, 1, 2, static_cast<unsigned>(local.category), local.hunt.number,
                          static_cast<unsigned>(phase)};
    unsigned saved[std::size(offsets)]{};
    for (unsigned i = 0; i < std::size(offsets); ++i)
        saved[i] = at<unsigned>(ui, offsets[i]);
    int result = -1;
    __try {
        for (unsigned i = 0; i < std::size(offsets); ++i)
            set(ui, offsets[i], args[i]);
        fn<void (*)(Address)>(finishSelection)(ui);
        result = at<int>(ui, 0x366C);
    } __finally {
        if (at<Address>(ui) == base + questSelectTable) {
            for (unsigned i = 0; i < std::size(offsets); ++i) {
                if (offsets[i] == 0x366C || at<unsigned>(ui, offsets[i]) == args[i])
                    set(ui, offsets[i], saved[i]);
            }
        }
    }
    return result;
}

int advanceOnce(Address ui, int phase) {
    __try { return advanceOriginal(ui, phase); }
    __except (onFault(GetExceptionCode())) {
        logHunt(local.hunt, "standby transition fault step=%d code=0x%08X", phase, GetExceptionCode());
        local.guard = {NativeFailure::PanelTransitionFault, "transition_fault"};
        return -1;
    }
}

Block verifyUi(const State& state, bool allowReplacement = false) {
    if (!state.ui.valid || state.ui.prepare.instances != 1 ||
        state.ui.prepare.flags != 0xB || state.ui.prepare.param != 8 || state.ui.prepare.rno)
        return {NativeFailure::PanelPrepareBlocked, "prepare_not_idle"};
    if (!state.screen || state.ui.select.instances != 1 ||
        (!allowReplacement && state.screen != local.screen))
        return {NativeFailure::PanelSelectionChanged, "screen_changed"};
    if (state.callback) return {NativeFailure::CallbackBusy, "selection_callback_busy"};
    if (state.selection == 11) return {NativeFailure::OriginalJoinActive, "original_flow_active"};
    if (state.special == 1) return {NativeFailure::SavePending, "special_save_pending"};
    const auto& select = state.ui.select;
    if ((select.flags != 0xB && select.flags != 9) || select.param != 8 || select.rno)
        return {NativeFailure::PanelSelectionChanged, "select_not_idle"};
    MenuDetail block{};
    if (menuState(local.manager, &block, &local.resident, local.screen) != Menu::None)
        return {NativeFailure::PanelMenuBlocked, block.name == "save metadata changed" ? "save_changed" : "menu_or_save"};
    if (selectionScreen(local.manager) != state.screen)
        return {NativeFailure::PanelSelectionChanged, "screen_changed"};
    return {};
}

// A menu rebuild can retire the original selection object during approval.
// Only adopt a unique, repeatedly observed idle replacement before step zero.
// A transition in progress, cancel and reset stay bound to the same object.
Block panelGuard(const State& state, Ms now) {
    const bool replacing = state.screen != local.screen;
    const bool canReplace = !local.calls && !local.sawPanel && !local.changedTarget &&
        recoveryObservers && !state.selection && !state.substep;
    const auto guard = pending.outcome().load() <= 0 ?
        Block{NativeFailure::PanelNoCallback, "no_accept_callback"} : verifyUi(state, canReplace);
    if (guard || !replacing) {
        local.candidate = 0;
        return guard;
    }
    if (state.screen != local.candidate || now - local.candidateLast > 500) {
        local.candidate = state.screen;
        local.candidateSince = now;
        local.candidateSamples = 0;
    }
    local.candidateLast = now;
    if (++local.candidateSamples < 3 || now - local.candidateSince < 300)
        return {NativeFailure::PanelSelectionChanged, "screen_stabilizing"};
    local.screen = state.screen;
    local.candidate = 0;
    logHunt(local.hunt, "selection screen rebound stable_ms=%llu samples=%u wait_ms=%llu",
            now - local.candidateSince, local.candidateSamples, now - local.connected);
    return {};
}

bool panelReady(Ms now, const State& state) {
    if (state.ui.prepareActive() && state.same && state.rescue && state.approvalState == 2 && state.phase == 1) {
        if (!local.visible || now - local.lastSample > 500) {
            local.visible = now;
            local.samples = 0;
        }
        local.lastSample = now;
        if (++local.samples >= 3 && now - local.visible >= 300) {
            local.confirmed = true;
            logHunt(local.hunt, "native standby confirmed room_match=1 approval=2 phase=1 "
                    "panel_stable_ms=%llu samples=%u calls=%u elapsed_ms=%llu",
                    now - local.visible, local.samples, local.calls, now - local.time);
            return true;
        }
    } else {
        local.visible = 0;
        local.samples = 0;
    }
    return false;
}

JoinProgress preparePanel(Address net, Address q, Ms now, const State& state) {
    if (!local.connected) {
        local.connected = now;
        logHunt(local.hunt, "native room confirmed approval=2 phase=1 callback=%d elapsed_ms=%llu waiting_for_panel=1",
                pending.outcome().load() > 0, now - local.time);
    }
    const auto age = now - local.connected;
    if (panelReady(now, state)) {
        release(net);
        return JoinProgress::Ready;
    }
    // If a blocker clears at the last moment, let the already started 0/2/4
    // sequence finish across frames. No new sequence starts after 10 seconds.
    const bool completing = local.calls && now - local.completionStart < completionGrace;
    if (age >= panelTimeout && !completing) {
        failure = local.guard && !local.visible ? local.guard.detail : NativeFailure::PanelNotVisible;
        logHunt(local.hunt, "native standby not confirmed wait_ms=%llu calls=%u next=%d guard=%s rollback=0",
                age, local.calls, local.next, local.guard ? local.guard.reason : "none");
        logLocalState(local.hunt, net, q, "panel_timeout", now - local.time);
        logSelection(local.hunt, "panel_timeout", findSelection(local.manager));
        logMenuSnapshot(local.hunt, local.manager);
        release(net);
        return JoinProgress::Unconfirmed;
    }
    // Allow the game first chance. A single native transition per update,
    // at most once per known stage. An unknown or stalled step is never retried.
    if (local.blocked || local.next == 5 || age < 300 || local.visible) return JoinProgress::Panel;
    const auto guard = panelGuard(state, now);
    if (guard) {
        if (!local.guard || (std::string_view(local.guard.reason) != guard.reason && now - local.lastGuard >= 500)) {
            logHunt(local.hunt, "native finish held reason=%s wait_ms=%llu prepare=%X/%X/%X instances=%u "
                    "select=%X/%X/%X instances=%u previous_screen=%d callback=%d state=%d step=%d",
                    guard.reason, age, state.ui.prepare.flags, state.ui.prepare.param, state.ui.prepare.rno,
                    state.ui.prepare.instances, state.ui.select.flags, state.ui.select.param, state.ui.select.rno,
                    state.ui.select.instances, local.screen == state.screen, state.callback, state.selection, state.substep);
            local.lastGuard = now;
        }
        local.guard = guard;
        return JoinProgress::Panel;
    }
    if (!standby(net, q, local.hunt) || local.edges != events()) return JoinProgress::Panel;
    local.guard = {};
    const int before = local.next;
    const int expected = before == 0 ? 2 : before == 2 ? 4 : 5;
    if (!local.calls) local.completionStart = now;
    ++local.calls;
    if constexpr (verboseTrace) logHunt(local.hunt, "native finish begin call=%u step=%d wait_ms=%llu", local.calls, before, age);
    // A fault can occur after the game has already performed a transition.
    // Keep observing its real panel, without reissuing that transition.
    local.next = advanceOnce(local.screen, before);
    local.blocked = local.next != expected;
    if (local.blocked && !local.guard)
        local.guard = {NativeFailure::PanelUnexpectedStep, "unexpected_step"};
    logHunt(local.hunt, "native finish returned step=%d next=%d expected=%d stop=%d",
            before, local.next, expected, local.blocked);
    if (local.next == 5 || local.blocked) logLocalState(local.hunt, net, q, "finish_return", now - local.time);
    return JoinProgress::Panel;
}
} // namespace

namespace {
// No UI or timeout heuristic is proof of failure. This only decides whether
// to accept the player's explicit reset of our still unconfirmed request.
const char* resetBlock(Address net, Address q, Party party, Ms now) {
    if (!joinDelayed() || pending.hunt != local.hunt || local.cancelAt) return "no_delayed_request";
    if (!recoveryObservers || !local.resident.window) return "missing_observers_or_save_sample";
    if (now - local.time >= watchLimit || local.stalledSamples < 3 ||
        !local.stalledSince || now - local.stalledSince < 2000) return "insufficient_evidence";
    if (local.sawRoom || local.sawPanel || local.changedTarget || local.dirtyStart ||
        local.confirmed || pending.outcome().load()) return "mixed_or_accepted";
    if (const auto changed = ownerChange(net, q, party)) return changed.reason;
    const auto state = inspectState(local.hunt, net, q);
    if (state.room || state.phase != -1 || !requestMatches(net, local.hunt) ||
        state.selection || state.substep || state.special) return "request_changed";
    if (const auto guard = verifyUi(state)) return guard.reason;
    return nullptr;
}
}

bool resetAvailable(Address net, Address q, Party party, Ms now) {
    return !resetBlock(net, q, party, now);
}

Notice resetFollow(Address net, Address q, Party party, Ms now, Ms issued) {
    const char* reason = issued > now || now - issued > 2000 || issued < local.time ||
        issued - local.time < joinTimeout ? "stale_or_early" : resetBlock(net, q, party, now);
    if (!reason && (pending.outcome().load() || inSession(net, 0) || !requestMatches(net, local.hunt) ||
                    ownerChange(net, q, party))) reason = "state_changed";
    if (reason) {
        logHunt(local.hunt, "manual reset refused reason=%s", reason);
        return Notice::ResetRefused;
    }
    // Keep listening through the last check. A late success still belongs
    // to this join, even if the reset command has already been queued.
    const auto hunt = local.hunt;
    if (resetBlock(net, q, party, now) || pending.outcome().load() || inSession(net, 0)) {
        logHunt(hunt, "manual reset refused reason=late_change");
        return Notice::ResetRefused;
    }
    detachCallback(net);
    if (resetBlock(net, q, party, now) || inSession(net, 0) || pending.outcome().load()) {
        // An in-flight result may arrive during removal. Keep polling the
        // original request so a late approval can still reach standby.
        logHunt(hunt, "manual reset refused reason=changed_during_detach");
        local.changedTarget |= at<Id>(net, 0x53758) != local.hunt.room;
        return Notice::ResetRefused;
    }
    release(net);
    local.cancelAt = now;
    local.resetSent = true;
    watchResidue(now);
    logHunt(hunt, "manual reset requested elapsed_ms=%llu", now - local.time);
    fn<void (*)(Address)>(abortRequest)(q);
    return Notice::ResetRequested;
}

JoinProgress pollJoin(Address net, Address q, Ms now, Party party) {
    failure = NativeFailure::None;
    if (!pending.net) return JoinProgress::None;
    const auto elapsed = now - pending.time;
    reportCallback(now);
    const auto fail = [&](NativeFailure detail) {
        failure = detail;
        if (!local.connected) watchResidue(now);
        release(net);
        local = {};
        return JoinProgress::Failed;
    };
    if (const auto reason = ownerChange(net, q, party)) {
        logHunt(pending.hunt, "native join stopped - %s elapsed_ms=%llu", reason.reason, elapsed);
        logLocalState(local.hunt, net, q, "interrupted", elapsed);
        return fail(reason.detail);
    }
    const auto s = inspectState(local.hunt, net, q);
    local.trace.sample(local.hunt, s, "follower", now, local.time);
    local.sawRoom |= s.room;
    local.sawPanel |= s.ui.prepareActive();
    const auto expected = at<Id>(net, 0x53758);
    local.changedTarget |= expected && expected != local.hunt.room;
    if (!s.room && !pending.outcome().load() && s.phase == -1 && requestMatches(net, local.hunt)) {
        if (!local.stalledSince) local.stalledSince = now;
        ++local.stalledSamples;
    } else {
        local.stalledSince = 0;
        local.stalledSamples = 0;
    }
    if (s.room && !s.same) {
        logHunt(pending.hunt, "native join stopped - different room elapsed_ms=%llu", elapsed);
        return fail(NativeFailure::DifferentRoom);
    }
    if (s.same && s.rescue && s.approvalState == 2 && s.phase == 1 && pending.outcome().load() >= 0) {
        local.cancelAllowed = pending.outcome().load() > 0;
        return preparePanel(net, q, now, s);
    }
    if (local.connected) {
        // Never drive the completion routine again if approval or SOS identity regresses.
        logHunt(local.hunt, "native join stopped - approval changed rollback=0 elapsed_ms=%llu", elapsed);
        return fail(NativeFailure::ApprovalChanged);
    }
    const auto status = s.approvalState;
    const auto phase = status > 0 ? s.phase : -1;
    const bool denied = s.same && (status == 0 ||
        (phase == 0 && !fn<bool (*)(Address)>(localOwnsQuest)(net)));
    if ((denied && pending.outcome().load() <= 0) || (pending.outcome().load() < 0 && !s.room)) {
        const bool owned = !local.delayed && pending.outcome().load() < 0 && !local.sawRoom && !local.sawPanel &&
            !local.dirtyStart && !local.changedTarget && !s.special && requestMatches(net, local.hunt);
        logHunt(pending.hunt, "native SOS join rejected reason=%s approval=%d phase=%d elapsed_ms=%llu rollback=%d",
                denied ? "approval" : "callback", status, phase, elapsed, owned);
        fail(denied ? NativeFailure::ApprovalDenied : NativeFailure::CallbackRejected);
        if (owned && pending.outcome().load() < 0 && !inSession(net, 0))
            fn<void (*)(Address)>(abortRequest)(q);
        return JoinProgress::Failed;
    }
    if (elapsed >= watchLimit) {
        logHunt(pending.hunt, "recovery watch expired rollback=0 elapsed_ms=%llu", elapsed);
        return fail(NativeFailure::WatchExpired);
    }
    if (elapsed >= joinTimeout && !local.delayed) {
        local.delayed = true;
        local.resetHint = resetAvailable(net, q, party, now);
        logHunt(pending.hunt, "native SOS status timed out room_match=%d approval=%d phase=%d rollback=0 elapsed_ms=%llu "
                "reset_available=%d target_match=%d", s.same, status, phase, elapsed, local.resetHint,
                expected == local.hunt.room);
        logLocalState(local.hunt, net, q, "delayed", elapsed);
        return JoinProgress::Delayed;
    }
    if (status != pending.lastApproval || phase != pending.lastPhase ||
        now - pending.lastReport >= (local.delayed ? 15000 : 2000)) {
        pending.lastApproval = status;
        pending.lastPhase = phase;
        pending.lastReport = now;
        if constexpr (verboseTrace) logHunt(pending.hunt, "native join waiting room_match=%d approval=%d phase=%d elapsed_ms=%llu",
                s.same, status, phase, elapsed);
    }
    return JoinProgress::Waiting;
}

Notice observeFollow(Address net, Address q, Party party, Ms now) {
    if (joinDelayed() && !local.resetHint && resetAvailable(net, q, party, now)) {
        local.resetHint = true;
        logHunt(local.hunt, "recovery manual reset now available");
        return Notice::ResetAvailable;
    }
    if (!local.hunt.valid() || pending.net) return Notice::None;
    const auto age = now - local.time;
    if (local.cancelAt) {
        const bool valid = q && net && q == local.q && net == local.net && local.hunter == hunterNow() &&
                           party == local.party && inTown() && at<unsigned>(singleton(area), 0xD328) == local.zone;
        const bool reset = local.resetSent;
        const bool cleared = valid && !at<int>(q, 0x54) && currentNumber(q) == 0xFFFFFFFFu &&
                             !inSession(net, 0) && (!reset || (!at<Byte>(net, 0x5837A2) &&
                             !at<Byte>(net, 0x5837C9) && !at<Byte>(net, 0x549D5)));
        if (valid && !cleared && now - local.cancelAt < 5000 && party == local.party &&
            (currentNumber(q) == local.hunt.number || currentNumber(q) == 0xFFFFFFFFu))
            return Notice::None;
        logHunt(local.hunt, "manual %s finished cleared=%d elapsed_ms=%llu",
                reset ? "reset" : "cancel", cleared, now - local.cancelAt);
        if (valid && !cleared && !inSession(net, 0)) watchResidue(now);
        logLocalState(local.hunt, net, q, "cancel_result", age);
        local = {};
        if (reset) return cleared ? Notice::ResetDone : Notice::ResetUnconfirmed;
        return cleared ? Notice::Cancelled : Notice::CancelUnconfirmed;
    }
    const auto reason = ownerChange(net, q, party);
    if (reason || age >= watchLimit) {
        if constexpr (verboseTrace) logHunt(local.hunt, "follow watch ended reason=%s elapsed_ms=%llu",
                reason ? reason.reason : "watch_limit", age);
        logLocalState(local.hunt, net, q, "watch_end", age);
        local = {};
    } else if (now - local.lastWatch >= (!local.confirmed || age < 30000 ? 150 : 500)) {
        local.lastWatch = now;
        const auto s = inspectState(local.hunt, net, q);
        local.trace.sample(local.hunt, s, local.confirmed ? "post_standby" : "post_timeout", now, local.time);
        if (!local.confirmed && panelReady(now, s)) {
            logHunt(local.hunt, "late_panel result=standby elapsed_ms=%llu", age);
            return Notice::Joined;
        }
    }
    return Notice::None;
}

bool canOfferCancel() noexcept {
    return recoveryObservers && local.hunt.valid() && local.cancelAllowed && !local.confirmed && !local.cancelAt && !pending.net;
}

Notice cancelFollow(Address net, Address q, Party party, Ms now, Ms issued) {
    const auto hunt = local.hunt;
    const char* reason = nullptr;
    if (!hunt.valid() || !local.connected || !local.cancelAllowed || pending.net) reason = "no_completed_follow";
    else if (local.confirmed) reason = "use_original_panel";
    else if (!recoveryObservers) reason = "missing_observers";
    else if (local.cancelAt) reason = "already_requested";
    else if (issued < local.connected || issued > now || now - issued > 2000) reason = "stale_command";
    else if (const auto changed = ownerChange(net, q, party)) reason = changed.reason;
    else if (!standby(net, q, hunt) || fn<bool (*)(Address)>(localOwnsQuest)(net))
        reason = "no_matching_sos";
    else if (at<unsigned>(q, 0x131FC) == 1) reason = "special_save_pending";
    else {
        const auto state = inspectState(hunt, net, q);
        if (state.ui.prepareActive()) reason = "use_original_panel";
        else if (const auto guard = verifyUi(state)) reason = guard.reason;
    }
    if (reason) {
        logHunt(hunt, "manual cancel refused reason=%s", reason);
        return Notice::CancelRefused;
    }
    local.cancelAt = now;
    logHunt(hunt, "manual cancel requested room_match=1 elapsed_ms=%llu", now - local.time);
    fn<void (*)(Address)>(abortRequest)(q);
    return Notice::CancelRequested;
}

} // namespace together::mhw
