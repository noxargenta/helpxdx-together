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

struct Pending {
    // One signed value keeps the result and raw callback code consistent.
    // Zero means no callback, the sign is acceptance, magnitude is code + 1.
    std::atomic<int> outcome{};
    int loggedOutcome{};
    int lastApproval{-2};
    int lastPhase{};
    Ms lastReport{};
    Address net{};
    Address q{};
    Hunt hunt{};
    Ms time{};
} pending;

void joined(void* context, bool accepted, Byte code) {
    if (context == &pending) pending.outcome.store(accepted ? code + 1 : -(code + 1));
}

void reportCallback(Ms now) {
    const int outcome = pending.outcome.load();
    if (!outcome || outcome == pending.loggedOutcome) return;
    pending.loggedOutcome = outcome;
    logHunt(pending.hunt, "native join callback accepted=%d code=%d elapsed_ms=%llu",
            outcome > 0, (outcome > 0 ? outcome : -outcome) - 1,
            static_cast<unsigned long long>(now - pending.time));
}

void release(Address net) {
    if (pending.net && net == pending.net)
        fn<Subscribe>(removeCallback)(net, &pending, &joined);
    reportCallback(tickMs());
    pending.net = 0;
    pending.q = 0;
    pending.hunt = {};
    pending.outcome.store(0);
}

bool checkSelection(Address q, Hunt hunt, const QuestRecord& record) {
    const auto screen = row.screen();
    const auto data = row.data();
    const auto number = record.number();
    const auto type = fn<int (*)(std::uint32_t, int)>(questCategory)(number, 0);
    if (type < 0 || type > 12) {
        logHunt(hunt, "eligibility - unknown category=%d", type);
        return false;
    }
    if ((type == 2 && !features.investigations) ||
        ((type == 4 || type == 9) && !features.special) ||
        (type == 9 && !features.expeditions)) {
        logHunt(hunt, "eligibility - optional quest interface unavailable category=%d", type);
        return false;
    }
    row.category = type;
    row.ui.fill(0);
    row.decoded.fill(0);
    fn<Address (*)(Address)>(initRecord)(data);
    fn<void (*)(Address, const QuestRecord*)>(unpackRecord)(data, &record);
    if (at<std::uint32_t>(data, 0x110) != number || at<Id>(data, 0x120) != record.start() ||
        at<Byte>(data, 0x17C) != record.capacity()) {
        logHunt(hunt, "eligibility - native record mismatch");
        return false;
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
            return false;
        }
        investigation = reinterpret_cast<Address>(row.investigation.data());
        fn<Address (*)(Address)>(investigationInit)(investigation);
        if (!fn<bool (*)(Address, int, Address)>(investigationFill)(screen, 0, investigation) ||
            at<std::uint32_t>(investigation, 8) != number) {
            logHunt(hunt, "eligibility - investigation record mismatch");
            return false;
        }
    } else {
        if (type != 4 && type != 9) {
            row.def = fn<Address (*)(Address, unsigned)>(getDefinition)(q, number);
            if (!row.def || at<std::uint32_t>(row.def, 0x30) != number) {
                logHunt(hunt, "eligibility - local quest definition unavailable");
                return false;
            }
        }
        rank = fn<std::uint16_t (*)(unsigned)>(questRank)(number);
        set(screen, 0x3418, rank);
    }
    int err = fn<CheckQuest>(canJoin)(screen, number, 0, row.def, investigation, rank, 0);
    if (err) {
        logHunt(hunt, "native quest eligibility rejected code=0x%08X category=%d rank=%u",
                static_cast<unsigned>(err), type, static_cast<unsigned>(rank));
        return false;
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
            auto ok = fn<bool (*)(Address, int, Address)>(expeditionFill)(row.screen(), 0, e);
            row.reading = false;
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
    state.pending = pending.net != 0;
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
    row.reading = true;
    const auto result = checkSelection(q, hunt, record);
    row.reading = false;
    return result;
}

bool submit(Address net, Address q, Hunt hunt, const QuestRecord& record, const Resident& resident) {
    const char* reason = nullptr;
    if (!idle(net, q)) reason = "hunter busy";
    else if (record.verify(hunt) != Check::Ready) reason = "room changed or full";
    else if (!eligible(q, hunt, record)) reason = "eligibility rejected";
    else if (!idle(net, q)) reason = "hunter changed during eligibility check";
    else if (menuState(singleton(gui), nullptr, &resident) != Menu::None) reason = "window changed";
    if (reason) {
        logHunt(hunt, "native submit stopped - %s", reason);
        return false;
    }
    logHunt(hunt, "native submit checks passed category=%d members=%u capacity=%u",
            row.category, record.members(), record.capacity());
    pending.outcome.store(0);
    if (!fn<Subscribe>(onJoined)(net, &pending, &joined)) {
        logHunt(hunt, "native join listeners busy");
        return false;
    }
    pending.loggedOutcome = 0;
    pending.lastApproval = -2;
    pending.net = net;
    pending.q = q;
    pending.hunt = hunt;
    pending.time = tickMs();
    logHunt(hunt, "native selecting quest category=%d", row.category);
    if (!selectQuest(q, hunt.number)) {
        logHunt(hunt, "native selection did not enter standby category=%d quest_state=%d number_match=%d",
                row.category, at<int>(q, 0x54), currentNumber(q) == hunt.number);
        release(net);
        return false;
    }

    logHunt(hunt, "native selection confirmed - requesting SOS room");
    // Same SOS state and by-ID request as the nonzero room branch at 0x1B032C1.
    set<Byte>(net, 0x5837A2, 1);
    fn<Toggle>(markRescue)(net, true);
    const bool queued = fn<bool (*)(Address, unsigned, Id, bool)>(joinRoom)(net, 0, hunt.room, true);
    if (!queued) {
        release(net);
        fn<Toggle>(markRescue)(net, false);
        set<Byte>(net, 0x5837A2, 0);
        fn<void (*)(Address)>(abortRequest)(q);
        logHunt(hunt, "native join not queued category=%d rollback=1", row.category);
        return false;
    }
    logHunt(hunt, "native room request returned queued=1");
    set<Byte>(net, 0x5837C9, 1);
    fn<void (*)(Address)>(afterRequest)(q);
    logHunt(hunt, "native SOS join queued category=%d elapsed_ms=%llu", row.category,
            static_cast<unsigned long long>(tickMs() - pending.time));
    return true;
}

bool requestPending() noexcept { return pending.net != 0; }

bool requestFailed(Address net, Address q, Ms now) {
    if (!pending.net) return false;
    const auto elapsed = static_cast<unsigned long long>(now - pending.time);
    reportCallback(now);
    const char* reason = nullptr;
    if (pending.net != net || pending.q != q) reason = "manager changed";
    else if (!inSession(net, 1)) reason = "hall lost";
    else if (at<unsigned>(q, 0x54) != 1) reason = "quest selection cleared";
    else if (currentNumber(q) != pending.hunt.number) reason = "different quest";
    if (reason) {
        logHunt(pending.hunt, "native join stopped - %s elapsed_ms=%llu", reason, elapsed);
        release(net);
        return true;
    }
    if (standby(net, q, pending.hunt)) {
        logHunt(pending.hunt, "native standby confirmed room_match=1 approval=2 phase=1 elapsed_ms=%llu", elapsed);
        release(net);
        return false;
    }
    const bool inQuestRoom = inSession(net, 0);
    const bool sameRoom = inQuestRoom && at<Id>(net, 0x53748) == pending.hunt.room;
    if (inQuestRoom && !sameRoom) {
        logHunt(pending.hunt, "native join stopped - different room elapsed_ms=%llu", elapsed);
        release(net);
        return true;
    }
    const int status = sameRoom ? fn<Byte (*)(Address)>(approval)(q) : -1;
    const int phase = status > 0 ? at<int>(net, 0x583798) : -1;
    const bool denied = sameRoom && (status == 0 ||
        (phase == 0 && !fn<bool (*)(Address)>(localOwnsQuest)(net)));
    if (denied || (pending.outcome.load() < 0 && !inQuestRoom)) {
        logHunt(pending.hunt, "native SOS join rejected reason=%s approval=%d phase=%d elapsed_ms=%llu",
                denied ? "approval" : "callback", status, phase, elapsed);
        release(net);
        fn<void (*)(Address)>(abortRequest)(q);
        return true;
    }
    if (now - pending.time >= 15000) {
        // Only roll back a finished, disconnected request we can still identify.
        // A live approval or another quest is left entirely under game control.
        const bool abandoned = !inQuestRoom && at<int>(net, 0x53388) == -1 &&
            at<Id>(net, 0x53758) == pending.hunt.room && at<Byte>(net, 0x549D5) && inTown();
        logHunt(pending.hunt, "native SOS status timed out room_match=%d approval=%d phase=%d rollback=%d elapsed_ms=%llu",
                sameRoom, status, phase, abandoned, elapsed);
        release(net);
        if (abandoned) fn<void (*)(Address)>(abortRequest)(q);
        return true;
    }
    if (status != pending.lastApproval || phase != pending.lastPhase || now - pending.lastReport >= 2000) {
        pending.lastApproval = status;
        pending.lastPhase = phase;
        pending.lastReport = now;
        logHunt(pending.hunt, "native join waiting room_match=%d approval=%d phase=%d elapsed_ms=%llu",
                sameRoom, status, phase, elapsed);
    }
    return false;
}

} // namespace together::mhw
