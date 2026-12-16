#include "game.hpp"
#include "diagnostics.hpp"
#include "readiness.hpp"
#include "issues.hpp"

#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>

namespace together::mhw {
namespace {
using Byte = std::uint8_t;
Steam steam;
Follower follower;
Leader leader;
Ms selectedAt{};
Ms hostLastReport{};
unsigned hostDeparture{}, hostCancel{};
Party publishedBy{};
bool needsClear{}, writeFailed{};
Ms nextClear{};
std::optional<Offer> lastOffer;

struct Event {
    Command cmd{};
    Id hall{};
    Hunt hunt{};
    unsigned statusId{};
    Ms receivedAt{};
    unsigned departures{}, cancellations{};
};
std::atomic<unsigned> statusCounter{};

// Hooks can run outside sMhMain::move. Queue value copies, never UI object pointers.
struct Inbox {
    SRWLOCK lock = SRWLOCK_INIT;
    std::array<Event, 32> items{};
    unsigned first{};
    unsigned count{};
    void post(const Event& event) noexcept {
        AcquireSRWLockExclusive(&lock);
        if (count == items.size()) {
            first = (first + 1) % items.size();
            --count;
        }
        items[(first + count++) % items.size()] = event;
        ReleaseSRWLockExclusive(&lock);
    }
    bool pop(Event& result) noexcept {
        AcquireSRWLockExclusive(&lock);
        bool found = count > 0;
        if (found) {
            result = items[first];
            first = (first + 1) % items.size();
            --count;
        }
        ReleaseSRWLockExclusive(&lock);
        return found;
    }
} inbox;

struct Lookup {
    Hunt hunt{};
    Issue issue{};
    Offer offer{};
    bool denied{};
    unsigned event{};
    Ms lastProgress{};
    Ms requested{};
    Ms received{};
    Ms lastCheck{};
    Ms began{};
    unsigned tries{};
    unsigned totalQueries{};
    unsigned mismatchQuery{};
    bool startChanged{};
    bool requeryPending{};
    unsigned backRequests{};
    unsigned initialBackCount{};
    MenuDetail backTarget{};
    unsigned targetBackCount{};
    bool allowed{};
    bool refreshing{};
    bool querySent{};
    bool callbackSeen{};
    unsigned occupancy{};
    Resident resident{};
    bool saveChanged{};
    bool prepareChanged{};
    bool attempted{};
    bool refused{};
    bool waitingForScreen{};
    bool loggedNativeTable{};
    bool deferred{}, delayed{};
    Ms lastGuard{};
    char lastReason[176]{};
    std::optional<QuestRecord> record{};
} lookup;

struct LocalTime {
    char value[32]{};
    void capture() noexcept {
        SYSTEMTIME t{};
        GetLocalTime(&t);
        std::snprintf(value, sizeof(value), "%04u-%02u-%02uT%02u:%02u:%02u.%03u",
                      t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    }
};

// Main thread only. Keep independent snapshots so a busy invitation does not
// erase the result of a previous room query or an outstanding game request.
struct FollowHistory {
    Offer received{};
    LocalTime offeredAt{}, requestedAt{};
    const char* disposition{"received"};
    Hunt queried{}, attempted{};
    unsigned queries{}, queryEvent{}, attemptEvent{};
    Ms requested{}, elapsed{};
    const char* callback{"not_seen"};
    const char* result{"not_seen"};
    Issue issue{};
    bool submitted{};
    JoinProgress progress{};

    void queryResult(const char* outcome, Ms now) {
        if (std::string_view(callback) != "pending") return;
        callback = outcome;
        elapsed = now - requested;
    }

    void write(const char* state, Ms tick) const {
        logHunt({}, "catchup=%s", state);
        if (offeredAt.value[0])
            logHunt(received.hunt, "last_offer=received received_local=%s event=%08X result=%s",
                    offeredAt.value, eventLabel(received), disposition);
        else logHunt({}, "last_offer=not_seen");
        if (queries)
            logHunt(queried, "last_query=requested requested_local=%s event=%08X queries=%u callback=%s elapsed_ms=%llu",
                    requestedAt.value, queryEvent, queries, callback,
                    std::string_view(callback) == "pending" ? tick - requested : elapsed);
        else logHunt({}, "last_query=not_seen");
        if (attempted.valid())
            logHunt(attempted, "last_attempt=%s event=%08X submitted=%d code=%s reason=%s",
                    result, attemptEvent, submitted, issue.code, issue.reason);
        else logHunt({}, "last_attempt=not_seen");
        logNativeHistory();
    }
} history;

// These fields suppress repeated chat only. They never authorize or block a join.
struct Feedback {
    bool waiting{}, joined{}, panelMissing{};
    std::string_view code{};
    unsigned occupancy{};
} feedback;

const char* catchupState(const Party& party) {
    if (!follower.enabled()) return "off";
    if (party.isHost()) return leader.publishing() ? "broadcasting" : "leader";
    if (requestPending()) return history.progress == JoinProgress::Panel ? "waiting_panel" : "waiting_join";
    if (feedback.joined && followHunt().valid()) return "success";
    if (!party.valid() || !lastOffer) return "idle";
    if (follower.ineligible(*lastOffer)) return "ineligible";
    if (follower.stage() == Stage::Inspecting) return "checking";
    if (feedback.panelMissing) return "panel_unconfirmed";
    if (feedback.waiting) return "waiting_idle";
    return "retry_pending";
}

void traceCheck(const char* reason, const MenuDetail* detail = nullptr) {
    char text[176]{};
    if (detail && !detail->name.empty()) {
        std::snprintf(text, sizeof(text), "SOS check - %s %.*s flags=%X param=%X rno=%X", reason,
                      static_cast<int>(detail->name.size()), detail->name.data(),
                      detail->flags, detail->param, detail->rno);
    } else {
        std::snprintf(text, sizeof(text), "SOS check - %s", reason);
    }
    if (std::strcmp(lookup.lastReason, text) == 0) return;
    std::memcpy(lookup.lastReason, text, sizeof(text));
    logHunt(lookup.hunt, "%s elapsed_ms=%llu", text,
            static_cast<unsigned long long>(tickMs() - lookup.began));
}

bool protectionChanged(const MenuDetail& detail) {
    if (detail.name == "uGUIQuestPrepare")
        lookup.prepareChanged = true;
    else if (lookup.resident.window && (detail.name == "uGUICommonSaveLoad" ||
             detail.name == "save object changed" || detail.name == "save metadata changed"))
        lookup.saveChanged = true;
    else return false;
    cancelBack();
    traceCheck(lookup.prepareChanged ? "prepare state changed" : "save state changed", &detail);
    return true;
}

// A missing or faulting notification provider must not interrupt a submission.
// Do not redirect a local message through multiplayer chat.
std::atomic<int> lastNotice{-1}; // -1 = not attempted, 0 = log only, 1 = submitted

Address localChat() noexcept {
    __try { return singleton(chat); }
    __except (onFault(GetExceptionCode())) { return 0; }
}

bool deliverNotice(Address manager, const char* text) noexcept {
    __try {
        fn<void (*)(Address, const char*, float, int, bool)>(localMessage)(manager, text, 0.0f, -1, true);
        return true;
    } __except (onFault(GetExceptionCode())) {
        log("local notice fault", GetExceptionCode());
        return false;
    }
}

bool purpleMessage(Address manager, const char* text) {
    const bool submitted = manager && deliverNotice(manager, text);
    lastNotice.store(submitted ? 1 : 0);
    if (!submitted) logHunt({}, "local notice (log only) %s", text);
    return submitted;
}

bool formatJoined(char* text, std::size_t size, unsigned number) noexcept {
    __try {
        const auto name = fn<const char* (*)(Address, unsigned, int)>(questName)(singleton(quest), number, 0);
        if (!name || !name[0] || strnlen(name, 200) == 200) return false;
        std::snprintf(text, size, "[helpxdx-together] 已跟随所长接取「%s」，请自行确认出发。", name);
        return true;
    } __except (onFault(GetExceptionCode())) {
        log("quest name fault", GetExceptionCode());
        return false;
    }
}

const char* restrictions() noexcept {
    if (!features.frames) return "[HX801] 主循环不可用，当前仅提供诊断。";
    if (!features.host && !features.follow) return "[HX802] 带队接口不可用。[HX412] 跟随接口不可用。";
    if (!features.follow) return "[HX412] 自动跟随接口不可用。";
    if (!features.host) return "[HX802] 所长带队接口不可用。";
    return "";
}

Issue noticeIssue(Notice n) {
    switch (n) {
    case Notice::Full: return issues::Full;
    case Notice::JoinDelayed: return issues::SlowJoin;
    case Notice::Residual: return issues::Residual;
    case Notice::PanelMissing: {
        const auto issue = nativeIssue(nativeFailure());
        return issue ? issue : issues::PanelNotVisible;
    }
    default: return {};
    }
}

void showIssue(Hunt hunt, Issue issue, const char* hint = "") {
    char text[368]{};
    std::snprintf(text, sizeof(text), "[helpxdx-together] [%s] %s%s", issue.code, issue.text, hint);
    logHunt(hunt, "local notice code=%s reason=%s", issue.code, issue.reason);
    purpleMessage(localChat(), text);
}

void message(Notice n, Hunt hunt = {}, Issue issue = {}) {
    if (n == Notice::None) return;
    if (!issue) issue = noticeIssue(n);
    if (issue) {
        if (feedback.code != issue.code) {
            feedback.code = issue.code;
            showIssue(hunt, issue);
        }
        return;
    }
    const auto channelManager = localChat();
    char text[368]{};
    const char* body{};
    switch (n) {
    case Notice::Boot: case Notice::On: break;
    case Notice::Off: body = "自动跟随已关闭，输入 /helpxdx on 开启。"; break;
    case Notice::Joined:
        if (!channelManager || !formatJoined(text, sizeof(text), hunt.number))
            body = "已跟随所长接取救援任务，请自行确认出发。";
        break;
    default: return;
    }
    if (n == Notice::Boot || n == Notice::On) {
        const char* hint = features.commands ? (n == Notice::Boot ? "，输入 /helpxdx off 关闭。" : "。") :
            "。[HX803] 聊天指令不可用，请不要发送插件指令。";
        std::snprintf(text, sizeof(text), "[helpxdx-together] %s%s已开启%s%s",
            n == Notice::Boot ? TOGETHER_VERSION " " : "",
            features.follow ? "自动跟随" : "插件", hint, restrictions());
    } else if (body) std::snprintf(text, sizeof(text), "[helpxdx-together] %s", body);
    if (!purpleMessage(channelManager, text) || !verboseTraceEnabled()) return;
    if (n == Notice::Boot) log("startup notice submitted to local chat");
    else if (n == Notice::On || n == Notice::Off) log("command notice submitted to local chat");
}

Party queryParty(Address net) {
    if (!inSession(net, 1)) return {};
    Party p = steam.party(at<Id>(net, 0x54228));
    if (p.valid() && p.isHost() != fn<bool (*)(Address, unsigned)>(isLeader)(net, 1)) return {};
    return p;
}

Party partyNow(Address net) {
    __try { return queryParty(net); }
    __except (onFault(GetExceptionCode())) {
        // A failed identity read cannot authorize a join. Local chat still works.
        static Ms nextReport{};
        const auto tick = tickMs();
        if (tick >= nextReport) {
            log("hall identity fault", GetExceptionCode());
            nextReport = tick + 5000;
        }
        return {};
    }
}

void reportReadiness(Hunt hunt, const Readiness& s, const char* phase) {
    if (!verboseTraceEnabled()) return;
    logHunt(hunt, "%s area=%u quest_state=%d quest_selected=%d row_selected=%d special_selected=%d pending=%d "
            "town=%d hall=%d quest_room=%d quest_flag=%u net_state=%d reason=%s net_advisory=1",
            phase, s.zone, s.questState, s.selected, s.rowSelected, s.special, s.pending,
            s.town, s.hall, s.questRoom, s.questFlag, s.networkState, s.reason());
}

void showStatus(const Party& party, Address net, Address q, Address manager, Ms tick, const Event& event) {
    logCapabilities();
    const auto s = party.valid() ? readiness(net, q) : Readiness{};
    const char* role = !party.valid() ? "未确认集会所" : party.isHost() ? "所长" : "队员";
    const bool checking = follower.stage() == Stage::Inspecting;
    const auto baseline = checking ? lookup.resident : residentBeforeOffer();
    const bool accepted = baseline.window && baseline.party == party;
    const auto state = menuState(manager, nullptr, accepted ? &baseline : nullptr);
    const auto windows = observeQuestUi(manager);
    logSelection({}, "status", findSelection(manager));
    const auto catchup = std::string_view(catchupState(party));
    history.write(catchup.data(), tick);
    const char* info = !party.valid() ? "等待集会所确认" :
        !s.town ? "不在据点" :
        s.questRoom && s.hasQuest() && windows.prepareActive() ? "已有任务，待命面板已激活" :
        s.questRoom && s.hasQuest() ? "已进任务房，待命面板未确认" :
        catchup == "ineligible" ? "本轮参加条件未满足" :
        catchup == "waiting_panel" ? "等待待命面板" :
        catchup == "waiting_idle" ? "等待空闲后补接" :
        catchup == "retry_pending" ? "等待重试" :
        catchup == "broadcasting" ? "正在广播救援" :
        joinDelayed() ? "进房延迟，继续等待" :
        s.pending ? "等待接取确认" :
        residualRequest(net, q, party, tick) ? "上次请求尚未清除" :
        s.hasQuest() ? "已有任务" : s.questRoom ? "已在任务房" : !s.hall ? "未连接集会所" :
        !follower.enabled() ? "未监听救援" :
        party.isHost() ? (features.host ? "可选择救援" : "请手动响应救援") :
        !features.follow ? "请手动接取" :
        state == Menu::Wait ? "等待窗口状态确认" : state == Menu::Back ? "有菜单开启" :
        checking ? "正在核对救援" : "空闲";
    char text[384]{};
    auto hunt = party.isHost() ? leader.target() : follower.target();
    if (!hunt.valid()) hunt = followHunt();
    const auto now = tickMs();
    logHunt(hunt, "manual status enabled=%d role=%s stage=%s menu=%s id=%u version=%s delay_ms=%llu reason=%s",
            follower.enabled(),
            !party.valid() ? "unconfirmed" : party.isHost() ? "leader" : "follower",
            checking ? "inspecting" : follower.stage() == Stage::Submitted ? "submitted" : "idle",
            party.isHost() ? "not_applicable" :
            state == Menu::Wait ? "wait" : state == Menu::Back ? "back" : "clear",
            event.statusId, TOGETHER_VERSION,
            static_cast<unsigned long long>(now >= event.receivedAt ? now - event.receivedAt : 0), s.reason());
    reportReadiness(hunt, s, "hunter snapshot");
    if (features.follow && party.valid()) logLocalState(hunt, net, q, "status", 0);
    logObservation(hunt, tick, accepted);
    logMenuSnapshot(hunt, manager);
    std::snprintf(text, sizeof(text), "[helpxdx-together] " TOGETHER_VERSION " %s，%s，%s。%s",
                  follower.enabled() ? "已开启" : "已关闭", role, info, restrictions());
    purpleMessage(localChat(), text);
}

std::optional<QuestRecord> readTarget(Id room, bool diagnose = false) {
    const auto size = steam.field(room, "BinarySize");
    if (size != "253") {
        if (diagnose) {
            lookup.issue = size.empty() ? issues::SizeMissing : issues::SizeInvalid;
            traceCheck(size.empty() ? "missing BinarySize" : "unexpected BinarySize");
        }
        return {};
    }
    const auto binary = steam.field(room, "BinaryData");
    const auto record = parseRecord("253", binary);
    if (diagnose && !record) {
        lookup.issue = binary.empty() ? issues::DataMissing : issues::DataInvalid;
        traceCheck(binary.empty() ? "missing BinaryData" : "invalid BinaryData");
    }
    return record;
}

void roomSnapshot(const char* role, Hunt target, const std::optional<QuestRecord>& record) {
    if (!verboseTraceEnabled()) return;
    if (!record) {
        logHunt(target, "%s room snapshot missing", role);
        return;
    }
    const Hunt observed{target.room, record->start(), record->number()};
    logHunt(target, "%s room snapshot observed_sos=%08X start=%s observed_quest=%u members=%u capacity=%u",
            role, huntLabel(observed), !observed.started ? "zero" :
            observed.started == target.started ? "match" : "changed",
            observed.number, record->members(), record->capacity());
}

// Only clear metadata that this player previously published. Steam::write
// rechecks the current hall and local identity before writing, even on exit.
void clearBroadcast(Ms tick) {
    if (!publishedBy.valid() || tick < nextClear) return;
    if (steam.write(publishedBy, {})) {
        log("host cleared SOS");
        publishedBy = {};
        needsClear = false;
        nextClear = 0;
    } else {
        if (!needsClear) log("host clear deferred - member data unavailable");
        needsClear = true;
        nextClear = tick + 1000;
    }
}

void publish(const Party& party, Seconds now, Ms tick, bool joined, bool cancelled,
             const char* stopped = nullptr) {
    const auto hunt = leader.target();
    if (!hunt.valid()) return;
    // standby() has confirmed the selected quest number and exact room. Read
    // that room only, without starting a Steam query or delaying the broadcast.
    std::optional<QuestRecord> room;
    Id verifiedStart{};
    if (joined && !cancelled && leader.publicationDue(tick) && party.isHost() && follower.enabled()) {
        room = readTarget(hunt.room);
        if (room) {
            const Hunt joinedHunt{hunt.room, room->start(), hunt.number};
            if (room->verify(joinedHunt) == Check::Ready) verifiedStart = joinedHunt.started;
        }
    }
    const bool wasPublishing = leader.publishing();
    const auto change = leader.update(party, now, tick, follower.enabled(), joined, cancelled, verifiedStart);
    const auto elapsed = static_cast<unsigned long long>(tick - selectedAt);
    if (!leader.target().valid()) {
        const char* reason = stopped ? stopped : !follower.enabled() ? "disabled" : !party.isHost() ?
            "hall_changed" : cancelled ? "cancelled_or_replaced" : "left_standby";
        logHunt(hunt, "host stopped reason=%s elapsed_ms=%llu published=%d", reason, elapsed, wasPublishing);
        if (wasPublishing) clearBroadcast(tick);
        writeFailed = false;
        return;
    }
    if (!change.send) {
        if (verboseTraceEnabled() && leader.target().valid() && !joined && tick - hostLastReport >= 2000) {
            hostLastReport = tick;
            logHunt(hunt, "host waiting for standby elapsed_ms=%llu", elapsed);
        }
        return;
    }
    const auto outgoing = leader.publishing() ? leader.target() : hunt;
    const auto offer = decode(change.value.data());
    if (verboseTraceEnabled() && offer && (!wasPublishing || hunt != outgoing)) {
        if (!wasPublishing) {
            const char* source = !room ? "list_missing_cache" : !verifiedStart ? "list_invalid_cache" :
                hunt == outgoing ? "room_match" : "room_corrected";
            logHunt(outgoing, "host identity source=%s listed_sos=%08X event=%08X",
                    source, huntLabel(hunt), eventLabel(*offer));
        } else {
            logHunt(outgoing, "host standby stamp corrected previous_sos=%08X event=%08X",
                    huntLabel(hunt), eventLabel(*offer));
        }
        roomSnapshot("host", hunt, room);
    }
    if (!steam.write(party, change.value)) {
        if (!writeFailed) showIssue(outgoing, issues::BroadcastWrite);
        writeFailed = true;
        logHunt(outgoing, "member data unavailable elapsed_ms=%llu", elapsed);
    } else if (offer) {
        const bool recovered = writeFailed;
        writeFailed = false;
        publishedBy = party;
        needsClear = false;
        nextClear = 0;
        const auto age = offer->pulse - offer->issued;
        if (age == 0 || recovered)
            logHunt(outgoing, "host published SOS selection_to_publish_ms=%llu event=%08X", elapsed, eventLabel(*offer));
        else if (verboseTraceEnabled() && (age == 5 || age == 10 || age % 30 == 0)) {
            logHunt(outgoing, "host heartbeat age_s=%u event=%08X", age, eventLabel(*offer));
            if (hunt == outgoing) roomSnapshot("host", outgoing, room);
        }
    }
}

bool canRecheckStart(Ms now) {
    // Reserve the final 1.5 s of the original 10 s window for the last callback.
    return lookup.totalQueries < 6 && now - lookup.began <= 8500 &&
           now - lookup.requested >= (lookup.totalQueries < 3 ? 900u : 1400u);
}

void request(Hunt hunt, Ms now) {
    // Never reuse an earlier callback while a refresh is owed.
    lookup.requeryPending = lookup.mismatchQuery != 0 && !canRecheckStart(now);
    if (lookup.requeryPending) return;
    lookup.requested = now;
    lookup.received = 0;
    lookup.callbackSeen = false;
    ++lookup.tries;
    ++lookup.totalQueries;
    lookup.querySent = steam.request(hunt.room);
    history.requestedAt.capture();
    history.queried = hunt;
    history.queryEvent = lookup.event;
    history.queries = lookup.totalQueries;
    history.requested = now;
    history.callback = lookup.querySent ? "pending" : "refused";
    history.elapsed = 0;
    if constexpr (verboseTrace) logHunt(hunt, "Steam room query attempt=%u total=%u refresh=%d sent=%d elapsed_ms=%llu",
            lookup.tries, lookup.totalQueries, lookup.refreshing, lookup.querySent,
            static_cast<unsigned long long>(now - lookup.began));
}

Issue selectionIssue(const SelectionWindow& selection) {
    if (!selection.valid) return issues::GuiInvalid;
    if (selection.conflicts) return issues::ScreenConflict;
    if (selection.tables > 1 || selection.named + selection.unnamed > 1) return issues::MultipleScreens;
    if (!selection.tables && selection.named) return issues::ScreenMismatch;
    return issues::ScreenMissing;
}

Issue busyIssue(const Readiness& local) {
    if (!local.town) return issues::OutsideTown;
    if (!local.hall) return issues::Offline;
    if (local.hasQuest()) return issues::HasQuest;
    if (local.pending) return issues::PendingJoin;
    if (local.questRoom) return issues::InRoom;
    return issues::HunterBusy;
}

Check inspect(Address q, Hunt target, Ms tick) {
    if (tick - lookup.lastCheck < 65) return Check::Pending;
    lookup.lastCheck = tick;
    if (lookup.requeryPending) {
        request(target, tick);
        return tick - lookup.requested < 1500 ? Check::Pending : Check::Unavailable;
    }
    const bool fresh = steam.fresh(target.room);
    if (fresh) history.queryResult("success", tick);
    else if (steam.roomFailed(target.room)) history.queryResult("failed", tick);
    if (!fresh) {
        lookup.issue = !lookup.querySent ? issues::QueryRefused :
            steam.roomFailed(target.room) ? issues::QueryFailed : issues::QueryTimeout;
        traceCheck(!lookup.querySent ? "room query rejected" :
                   steam.roomFailed(target.room) ? "room callback failed" : "waiting for room callback");
    } else if (!lookup.callbackSeen) {
        lookup.callbackSeen = true;
        if constexpr (verboseTrace) logHunt(target, "Steam room callback observed attempt=%u wait_ms=%llu", lookup.tries,
                static_cast<unsigned long long>(tick - lookup.requested));
    }
    const auto record = fresh ? readTarget(target.room, true) : std::nullopt;
    const auto state = record ? record->verify(target) : Check::Unavailable;
    if (state == Check::Unavailable) {
        cancelBack();
        const bool differentStart = record && record->number() == target.number &&
                                    record->start() != target.started;
        if (differentStart) {
            lookup.issue = issues::StartChanged;
            traceCheck("SOS start time changed");
            if (lookup.mismatchQuery != lookup.totalQueries) {
                lookup.mismatchQuery = lookup.totalQueries;
                roomSnapshot("follower", target, record);
            }
            lookup.startChanged = true;
            lookup.received = 0;
            lookup.allowed = false;
        } else if (record) {
            lookup.issue = record->number() != target.number ? issues::QuestChanged : issues::RecordInvalid;
            traceCheck(record->number() != target.number ? "quest number changed" :
                       "invalid room members or quest fields");
        }
        const bool retry = differentStart ? canRecheckStart(tick)
                                          : lookup.tries < 3 && tick - lookup.requested >= 900;
        if (retry) request(target, tick);
        return tick - lookup.requested < 1500 ? Check::Pending : Check::Unavailable;
    }
    lookup.issue = {};
    if (lookup.startChanged) {
        roomSnapshot("follower", target, record);
        lookup.startChanged = false;
    }
    const auto occupancy = (record->capacity() << 8) | record->members();
    if (record->capacity() == 2 && feedback.occupancy != occupancy) {
        char text[180]{};
        std::snprintf(text, sizeof(text), "[helpxdx-together] 当前救援任务最多允许2人参加，当前人数为%u/2。",
                      record->members());
        purpleMessage(localChat(), text);
    }
    feedback.occupancy = occupancy;
    if (occupancy != lookup.occupancy || !lookup.received) {
        lookup.occupancy = occupancy;
        if constexpr (verboseTrace) logHunt(target, "room members=%u capacity=%u refresh=%d", record->members(),
                record->capacity(), lookup.refreshing);
    }
    if (!lookup.received) {
        lookup.received = tick;
        traceCheck(lookup.refreshing ? "room refreshed" : "room matched");
    }
    if (!lookup.allowed || !lookup.record || lookup.record->data != record->data) {
        if (!eligible(q, target, *record)) {
            lookup.issue = nativeIssue(nativeFailure());
            lookup.denied = nativeFailure() == NativeFailure::EligibilityRejected;
            traceCheck("local eligibility check failed");
            return Check::Unavailable;
        }
        lookup.allowed = true;
        lookup.record = record;
        traceCheck("eligibility passed");
    }
    MenuDetail detail{};
    if (lookup.saveChanged || lookup.prepareChanged) return Check::Pending;
    switch (menuState(singleton(gui), &detail, &lookup.resident)) {
    case Menu::Back:
        lookup.issue = issues::MenuOpen;
        if (lookup.backTarget != detail) {
            lookup.backTarget = detail;
            lookup.targetBackCount = backPulseCount();
        }
        // A registered menu can remain present even after the user backs out.
        if (!features.keyboard || backPulseCount() - lookup.targetBackCount >= 3 ||
            backPulseCount() - lookup.initialBackCount >= 8) {
            cancelBack();
            traceCheck("waiting for manual close", &detail);
            return Check::Pending;
        }
        traceCheck("closing menu", &detail);
        return Check::Menu;
    case Menu::Wait:
        cancelBack();
        if (protectionChanged(detail)) return Check::Pending;
        lookup.issue = detail.name.empty() ? issues::GuiInvalid : issues::WindowWait;
        traceCheck(detail.name.empty() ? "GUI list unavailable" : "waiting for window", &detail);
        return Check::Pending;
    case Menu::None:
        cancelBack();
        break;
    }
    // Stay in Inspecting while the game registers the real selection window.
    // A recheck must never start a second native request or extend the offer.
    const auto selection = findSelection(singleton(gui));
    if (!selection.object) {
        if (!lookup.waitingForScreen) logSelection(target, "unavailable", selection, tick - lookup.began);
        lookup.issue = selectionIssue(selection);
        lookup.waitingForScreen = true;
        traceCheck("selection screen unavailable");
        return Check::Pending;
    }
    if (lookup.waitingForScreen || (selection.unnamed && !lookup.loggedNativeTable)) {
        logSelection(target, lookup.waitingForScreen ? "recovered" : "identified", selection, tick - lookup.began);
        lookup.loggedNativeTable |= selection.unnamed != 0;
    }
    lookup.waitingForScreen = false;
    // Refresh only when we can submit. A slow but valid callback must not
    // immediately invalidate itself by being older than its request timestamp.
    if (tick - lookup.received >= 1500) {
        traceCheck("refreshing after wait");
        lookup.refreshing = true;
        lookup.tries = 0;
        request(target, tick);
        return Check::Pending;
    }
    traceCheck("ready to submit");
    return Check::Ready;
}

bool confirm(const Party& party, Hunt hunt, Address net, Address q) {
    const auto current = partyNow(net);
    if (party != current || !follower.enabled() || !idle(net, q)) {
        lookup.issue = party != current ? issues::HallChanged : busyIssue(readiness(net, q));
        traceCheck("hall or hunter changed before submit");
        return false;
    }
    auto latest = steam.read(current);
    if (!latest || !latest->valid(current) || latest->hunt != hunt || !follower.tracking(*latest)) {
        lookup.issue = !latest ? issues::BroadcastGone :
            !latest->valid(current) ? issues::BroadcastInvalid : issues::BroadcastReplaced;
        traceCheck("offer changed before submit");
        return false;
    }
    if (!steam.fresh(hunt.room)) {
        lookup.issue = issues::RoomInvalidated;
        traceCheck("room data invalidated before submit");
        return false;
    }
    const auto verified = readTarget(hunt.room, true);
    if (!verified) return false;
    MenuDetail detail{};
    if (menuState(singleton(gui), &detail, &lookup.resident) != Menu::None) {
        lookup.issue = issues::WindowChanged;
        traceCheck("window opened before submit", &detail);
        logMenuSnapshot(hunt, singleton(gui));
        return false;
    }
    const bool ok = submit(net, q, hunt, *verified, lookup.resident, party, lookup.attempted);
    if (!ok) {
        lookup.issue = nativeIssue(nativeFailure());
        lookup.denied = nativeFailure() == NativeFailure::EligibilityRejected;
        traceCheck("native submit declined");
    }
    return ok;
}

// A call may fail either before the listener exists or after the game has
// queued the join. In the latter case keep observing it. Never submit twice.
bool submitOnce(const Party& party, Hunt hunt, Address net, Address q) {
    __try { return confirm(party, hunt, net, q); }
    __except (onFault(GetExceptionCode())) {
        const bool pending = requestPending();
        if (!pending) lookup.issue = issues::SubmitFault;
        logHunt(hunt, "submit fault code=0x%08X pending=%d", GetExceptionCode(), pending);
        return pending;
    }
}

bool steamReady{};
Steam::State lastSteamState{Steam::State::Ready};
const char* connectionMessage(Steam::State state) {
    switch (state) {
    case Steam::State::MissingLibrary: return "waiting for steam_api64.dll";
    case Steam::State::MissingExports: return "Steam matchmaking exports unavailable";
    case Steam::State::NoUser: return "waiting for Steam login";
    case Steam::State::NoInterfaces: return "waiting for Steam interface initialization";
    case Steam::State::NoTime: return "waiting for Steam server time";
    case Steam::State::NoIdentity: return "waiting for Steam user identity";
    default: return "Steam matchmaking available";
    }
}
// The hunter may exist during loading, before the local chat widget has settled.
struct StartupNotice {
    Address widget{};
    Address channel{};
    Address hunter{};
    Ms since{};
    Ms last{};
    bool done{};

    void update(Address playerObject, Address manager, Ms tick) {
        if (done) return;
        const auto window = at<Address>(manager, 0x13FD0);
        const auto current = localChat();
        if (!window || !current || !inTown()) {
            widget = 0;
            return;
        }
        if (widget != window || channel != current || hunter != playerObject || tick - last > 1500) {
            if (verboseTraceEnabled() && !last) log("hunter active");
            widget = window;
            channel = current;
            hunter = playerObject;
            since = tick;
        }
        last = tick;
        if (tick - since < 5000) return;
        message(Notice::Boot);
        if (!steamReady) showIssue({}, issues::SteamUnavailable);
        done = true;
    }
} startup;
Ms lastUpdate{};
Ms retrySteam{};
bool previousInGame{};
bool frameSeen{};
Party previousParty{};
}

void logCapabilities() noexcept {
    logHunt({}, "capabilities host=%d follow=%d commands=%d notices=%d main=%d menus=%d observers=%d",
            features.host, features.follow, features.commands, lastNotice.load(),
            features.frames, features.keyboard, recoveryObservers);
}

bool handleChat(Address sender, const char* value) {
    if (!sender || !value || sender != localChat()) return false;
    const auto length = strnlen(value, 80);
    if (length == 80) return false;
    const auto cmd = parseCommand({value, length});
    if (cmd == Command::Other) return false;
    command(cmd);
    return true;
}

void command(Command cmd) {
    if (cmd == Command::Off) cancelBack();
    Event event{cmd};
    if (cmd == Command::Status) {
        // Record receipt even if the next game update is delayed by a transition.
        event.statusId = ++statusCounter;
        event.receivedAt = tickMs();
        SYSTEMTIME t{};
        GetLocalTime(&t);
        logHunt({}, "command=\"/helpxdx status\" id=%u version=%s received_local=%04u-%02u-%02uT%02u:%02u:%02u.%03u",
                event.statusId, TOGETHER_VERSION, t.wYear, t.wMonth, t.wDay,
                t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    }
    // Log status receipt even when a frame callback cannot be installed.
    if (!features.frames) {
        logCapabilities();
        showIssue({}, issues::FramesMissing);
        return;
    }
    inbox.post(event);
}

void observeSelection(Address net, unsigned index) {
    ++manualSelections;
    if (!features.host || !net || net != singleton(network) || !inSession(net, 1) ||
        !fn<bool (*)(Address, unsigned)>(isLeader)(net, 1)) return;
    const auto count = at<unsigned>(net, 0x53890);
    const auto results = at<Address>(net, 0x538A0);
    if (!results || index >= count || count > 512) return;
    const auto entry = at<Address>(results, index * sizeof(Address));
    if (!entry) return;
    const auto fields = at<Address>(entry, 0x10);
    const auto original = at<Address>(entry, 0x28);
    if (!fields) return;
    auto room = at<Id>(entry, 0x20);
    if (original) {
        const auto other = at<Id>(original, 0x178);
        if (room && other && room != other) return;
        if (!room) room = other;
    }
    const Hunt hunt{room, at<Id>(fields, 0x120), at<unsigned>(fields, 0x110)};
    if (!hunt.valid() || !at<Id>(fields, 0x118)) {
        log("SOS row incomplete");
        return;
    }
    inbox.post({Command::Other, at<Id>(net, 0x54228), hunt, 0, 0, departureEvents.load(), cancelEvents.load()});
}

void update() {
    const auto tick = tickMs();
    if (tick - lastUpdate < 45) return;
    lastUpdate = tick;
    const auto pl = singleton(player);
    const auto q = singleton(quest);
    const auto net = singleton(network);
    const auto manager = singleton(gui);
    if (!frameSeen) {
        frameSeen = true;
        follower = {};
        leader = {};
        lastOffer.reset();
        lookup = {};
        steam.clearQuery();
        stopTracking(net);
        cancelBack();
        observeMenus({}, 0, tick);
        if constexpr (verboseTrace) log("startup cache initialized scope=plugin game_writes=0");
        log("main update active");
    }
    if (!steamReady && tick >= retrySteam) {
        retrySteam = tick + 5000;
        steamReady = steam.connect();
        if (steamReady || lastSteamState != steam.state()) {
            lastSteamState = steam.state();
            log(connectionMessage(lastSteamState));
        }
    }
    if (needsClear) clearBroadcast(tick);
    const auto hunter = pl ? at<Address>(pl, 0x50) : Address{};
    const bool inGame = hunter && q && manager;
    if (!inGame) {
        observeMenus({}, 0, tick);
        if (previousInGame) {
            if constexpr (verboseTrace) log("hunter inactive - clearing local follow state");
            if (auto hunt = follower.target(); hunt.valid()) logHunt(hunt, "tracking stopped - hunter inactive");
            publish(previousParty, 0, tick, false, true, "hunter_inactive");
            lastOffer.reset();
            cancelBack();
            follower.update({});
            lookup = {};
            steam.clearQuery();
            stopTracking(net);
        }
        previousInGame = false;
        previousParty = {};
        startup.widget = 0;
        return;
    }
    previousInGame = true;
    const auto party = steamReady ? partyNow(net) : Party{};
    if (party != previousParty) {
        lastOffer.reset();
        if (party.valid()) log(party.isHost() ? "hall role - leader" : "hall role - follower");
        else log("hall no longer confirmed");
        previousParty = party;
    }
    const auto now = party.isHost() ? steam.now() : 0;
    const auto watched = features.follow ? observeFollow(net, q, party, tick) : Notice::None;
    if (watched == Notice::Joined) {
        if (lastOffer && lastOffer->sameEvent(lookup.offer)) {
            feedback.joined = true;
            feedback.panelMissing = false;
        }
        history.result = "standby";
        history.issue = {};
        message(watched, followHunt());
    }
    Event event;
    while (inbox.pop(event)) {
        if (event.cmd == Command::Status) {
            showStatus(party, net, q, manager, tick, event);
            continue;
        }
        if (event.cmd == Command::Removed) {
            log("legacy local command removed game_writes=0");
            purpleMessage(localChat(), "[helpxdx-together] 该指令已移除。如需取消任务，请前往任务板或接待员处处理。");
            continue;
        }
        if (event.cmd != Command::Other) {
            if (event.cmd == Command::Off && follower.target().valid())
                logHunt(follower.target(), "tracking stopped - command off submitted=%d",
                        follower.stage() == Stage::Submitted);
            const auto notice = follower.command(event.cmd);
            if (!follower.enabled()) {
                lastOffer.reset();
                feedback = {};
                if (follower.stage() != Stage::Submitted) {
                    history.queryResult("stopped", tick);
                    steam.clearQuery();
                }
            }
            if (!startup.done && !follower.enabled()) {
                startup.done = true;
                if constexpr (verboseTrace) log("startup notice superseded by off command");
            }
            if (!follower.enabled()) publish(party, now, tick, false, true);
            message(notice);
            log(follower.enabled() ? "enabled" : "disabled locally");
        } else if (features.host && follower.enabled() && party.isHost() && event.hall == party.hall) {
            const bool repeat = leader.matchesSelection(event.hunt) && hostDeparture == event.departures &&
                                hostCancel == event.cancellations;
            if (leader.target().valid() && !repeat)
                publish(party, now, tick, false, true);
            leader.selected(party, event.hunt, tick);
            if (!repeat) {
                selectedAt = hostLastReport = tick;
                hostDeparture = event.departures;
                hostCancel = event.cancellations;
            }
            logHunt(event.hunt, "host selected SOS repeat=%d", repeat);
        } else if (event.hunt.valid()) {
            logHunt(event.hunt, "host selection skipped enabled=%d leader=%d same_hall=%d",
                    follower.enabled(), party.isHost(), event.hall == party.hall);
        }
    }
    startup.update(hunter, manager, tick);
    const auto chosen = leader.target();
    if (features.host) observeHost(chosen, net, q, tick);
    if (features.host && chosen.valid()) {
        const char* stop = hostDeparture != departureEvents.load() ? "departed" :
            hostCancel != cancelEvents.load() ? "cancelled" :
            !inTown() ? "left_town" :
            at<int>(q, 0x54) != 1 ? "quest_ended" :
            currentNumber(q) != chosen.number ? "quest_replaced" : nullptr;
        publish(party, now, tick, !stop && standby(net, q, chosen), stop != nullptr, stop);
    }

    if (!features.follow) return;
    const auto target = follower.target();
    const auto delayedBefore = joinDelayed();
    const auto pendingHunt = followHunt();
    const auto progress = pollJoin(net, q, tick, party);
    history.progress = progress;
    if (progress == JoinProgress::Delayed)
        message(Notice::JoinDelayed, pendingHunt);
    if (delayedBefore && progress == JoinProgress::Failed) {
        auto issue = nativeIssue(nativeFailure());
        if (!issue) issue = issues::RequestLost;
        history.result = "late_failure";
        history.issue = issue;
        logHunt(pendingHunt, "late failure code=%s reason=%s", issue.code, issue.reason);
        message(Notice::Failed, pendingHunt, issue);
    }
    // Switching off stops new offers. Keep feedback for an already queued
    // native request even after the offer state machine has gone idle.
    if (follower.stage() != Stage::Submitted &&
        (progress == JoinProgress::Ready || progress == JoinProgress::Unconfirmed)) {
        const auto result = progress == JoinProgress::Ready ? Notice::Joined : Notice::PanelMissing;
        logHunt(followHunt(), "%s result=%s", lookup.delayed ? "late join" : "submitted before switch",
                outcomeName(result));
        history.result = outcomeName(result);
        history.issue = noticeIssue(result);
        if (lastOffer && lastOffer->sameEvent(lookup.offer)) {
            feedback.joined = result == Notice::Joined;
            feedback.panelMissing = result == Notice::PanelMissing;
        }
        message(result, followHunt());
    }
    Frame frame{party, now, tick};
    const bool listening = follower.enabled() && party.valid() && !party.isHost();
    static Steam::ReadResult lastRead{};
    if (listening) {
        frame.remote = steam.read(party);
        const auto state = steam.readResult();
        if (state != lastRead) {
            if (state == Steam::ReadResult::Incompatible) showIssue({}, issues::ProtocolMismatch);
            if (state == Steam::ReadResult::Fault) showIssue({}, issues::SteamUnavailable);
            if (state == Steam::ReadResult::Malformed) showIssue({}, issues::BroadcastInvalid);
        }
        lastRead = state;
    } else lastRead = {};
    const auto local = listening ? readiness(net, q) : Readiness{};
    frame.idle = local.ready();
    frame.residual = residualRequest(net, q, party, tick);
    const bool exactTarget = frame.remote && follower.tracking(*frame.remote);
    const bool newOffer = frame.remote && (!lastOffer || !frame.remote->sameEvent(*lastOffer));
    if (newOffer) {
        const auto& o = *frame.remote;
        feedback = {};
        history.received = o;
        history.offeredAt.capture();
        history.disposition = o.valid(party) ? "received" : "invalid";
        logHunt(o.hunt, "follower received SOS valid=%d idle=%d event=%08X clock_check=off reason=%s",
                o.valid(party), frame.idle, eventLabel(o), local.reason());
        if (!o.valid(party) && follower.stage() == Stage::Idle) showIssue(o.hunt, issues::BroadcastInvalid);
    } else if (frame.remote && lastOffer && frame.remote->valid(party) && frame.remote->hunt != lastOffer->hunt) {
        history.received = *frame.remote;
        history.offeredAt.capture();
        logHunt(frame.remote->hunt, "follower standby stamp corrected previous_sos=%08X event=%08X",
                huntLabel(lastOffer->hunt), eventLabel(*frame.remote));
    }
    if (!frame.remote && !requestPending() && !followHunt().valid()) feedback = {};
    if (verboseTraceEnabled() && lastOffer && !frame.remote) logHunt(lastOffer->hunt, "leader offer no longer visible");
    lastOffer = frame.remote;
    if (!frame.idle) observeMenus({}, 0, tick);
    if (follower.stage() == Stage::Inspecting && exactTarget &&
        frame.remote->valid(party) && tick - lookup.began < lookupTimeout) {
        // Keep watching the frozen baseline even while waiting for a room callback.
        if (!lookup.saveChanged && !lookup.prepareChanged && tick - lookup.lastGuard >= 100) {
            lookup.lastGuard = tick;
            MenuDetail detail{};
            if (menuState(manager, &detail, &lookup.resident) == Menu::Wait) protectionChanged(detail);
        }
        if (frame.residual) {
            cancelBack();
            traceCheck("previous request still pending");
            lookup.deferred = true;
        } else if (lookup.saveChanged || lookup.prepareChanged) {
            cancelBack();
        } else if (frame.idle && lookup.deferred) {
            lookup.deferred = false;
            lookup.allowed = false;
            lookup.received = 0;
            logHunt(target, "previous request cleared - checking current SOS");
            request(target, tick);
        } else if (frame.idle) {
            frame.check = inspect(q, target, tick);
        }
    }
    if (follower.stage() == Stage::Submitted) {
        frame.joined = progress == JoinProgress::Ready;
        // Also release a submission interrupted before a listener was installed.
        frame.failed = progress == JoinProgress::Failed || progress == JoinProgress::None;
        frame.delayed = progress == JoinProgress::Delayed;
        frame.panelMissing = progress == JoinProgress::Unconfirmed;
    }
    frame.ineligible = lookup.denied;
    const auto priorStage = follower.stage();
    const bool inspecting = priorStage == Stage::Inspecting;
    auto step = follower.update(frame);
    if (progress == JoinProgress::Delayed) lookup.delayed = true;
    if (step.decision == OfferDecision::Older) history.disposition = "older";
    if (step.decision == OfferDecision::InProgress) history.disposition = "waiting_previous";
    if (step.decision == OfferDecision::Ineligible) history.disposition = "ineligible";
    // A retained broadcast can be read on every frame. Report a continuous
    // busy reason once, and don't label our own successful join as a new task.
    if (step.notice == Notice::Busy) {
        if (!followHunt().valid()) feedback.joined = feedback.panelMissing = false;
        const auto busy = busyIssue(local);
        const bool quiet = feedback.joined || feedback.panelMissing ||
            (feedback.waiting && feedback.code == busy.code) ||
            (requestPending() && lookup.offer.sameEvent(*frame.remote));
        if (!quiet) {
            feedback.waiting = true;
            history.disposition = "waiting_idle";
        } else step.notice = Notice::None;
    }
    // Only consider capacity on an actual refusal. An explicit local cancel
    // or a lost approval must take precedence over a populated lobby cache.
    const bool refused = nativeFailure() == NativeFailure::CallbackRejected || lookup.refused;
    if (step.notice == Notice::Failed && refused && lookup.attempted && lookup.hunt == step.hunt) {
        // Both a synchronous refusal and a failed callback reach this point.
        // Diagnose capacity only after the game has attempted this exact SOS.
        const auto room = readTarget(step.hunt.room);
        const bool same = room && room->verify(step.hunt) == Check::Ready;
        const bool full = same && room->members() >= room->capacity();
        logHunt(step.hunt, "post-join failure same_room=%d members=%u capacity=%u full=%d",
                same, room ? room->members() : 0u, room ? room->capacity() : 0u, full);
        if (full) step.notice = Notice::Full;
    }
    if (priorStage != Stage::Idle && follower.stage() == Stage::Idle && step.notice == Notice::None && (!party.valid() || party.isHost())) {
        logHunt(target, "tracking stopped - hall or role changed submitted=%d", priorStage == Stage::Submitted);
        showIssue(target, issues::HallChanged);
    }
    if (newOffer) {
        if (const auto reason = skipName(step.decision))
            logHunt(frame.remote->hunt, "offer skipped reason=%s event=%08X", reason, eventLabel(*frame.remote));
    }
    if (verboseTraceEnabled() && inspecting && follower.stage() == Stage::Inspecting && tick - lookup.lastProgress >= 2000) {
        lookup.lastProgress = tick;
        logHunt(target, "SOS waiting elapsed_ms=%llu queries=%u back_requests=%u back_pulses=%u last=%s",
                static_cast<unsigned long long>(tick - lookup.began), lookup.totalQueries, lookup.backRequests,
                backPulseCount() - lookup.initialBackCount,
                lookup.lastReason[0] ? lookup.lastReason : "pending");
        reportReadiness(target, local, "hunter snapshot");
        logMenuSnapshot(target, manager);
    }
    // A consumed broadcast can remain visible while the player is already idle.
    // Do not use the first frame of a new offer to establish the baseline.
    if (frame.idle && !inspecting && follower.stage() == Stage::Idle)
        observeMenus(party, hunter, tick);
    if (follower.stage() != Stage::Inspecting || step.decision == OfferDecision::Older) cancelBack();
    if (verboseTraceEnabled() && inspecting && follower.stage() != Stage::Inspecting) {
        logHunt(target,
            "SOS inspection finished - elapsed_ms=%llu queries=%u back_requests=%u back_pulses=%u save_changed=%d prepare_changed=%d",
            static_cast<unsigned long long>(tick - lookup.began), lookup.totalQueries,
            lookup.backRequests, backPulseCount() - lookup.initialBackCount,
            lookup.saveChanged, lookup.prepareChanged);
    }
    if (step.notice != Notice::None) {
        if (verboseTraceEnabled() && (step.notice == Notice::Joined || step.notice == Notice::PanelMissing))
            roomSnapshot("follower", step.hunt, readTarget(step.hunt.room));
        Issue issue = noticeIssue(step.notice);
        if (step.notice == Notice::Expired) {
            if (!frame.remote) {
                logHunt(target, "SOS stopped - leader message missing");
                issue = issues::BroadcastGone;
            } else if (!frame.remote->valid(party)) {
                issue = issues::BroadcastInvalid;
            } else if (!lookup.offer.sameEvent(*frame.remote)) {
                logHunt(target, "SOS stopped - leader target changed event=%08X", eventLabel(*frame.remote));
                issue = issues::BroadcastReplaced;
            } else {
                logHunt(target, "SOS stopped - local check timeout last=%s",
                        lookup.lastReason[0] ? lookup.lastReason : "pending");
                reportReadiness(target, local, "hunter at timeout");
                logMenuSnapshot(target, manager);
                if (frame.residual) {
                    step.notice = Notice::Residual;
                    issue = issues::Residual;
                } else if (lookup.saveChanged) issue = issues::SaveChanged;
                else if (lookup.prepareChanged) issue = issues::PrepareChanged;
                else if (!exactTarget) issue = issues::StartChanged;
                else {
                    issue = lookup.issue ? lookup.issue : issues::CheckTimeout;
                    if (lookup.waitingForScreen) logSelection(step.hunt, "timeout", findSelection(manager), tick - lookup.began);
                }
            }
        } else if (step.notice == Notice::Busy) {
            reportReadiness(step.hunt, local, "hunter busy");
            issue = busyIssue(local);
        } else if (step.notice == Notice::Unavailable) {
            issue = lookup.issue ? lookup.issue : issues::RecordInvalid;
        } else if (step.notice == Notice::Failed) {
            issue = lookup.issue ? lookup.issue : nativeIssue(nativeFailure());
            if (!issue) issue = issues::RequestLost;
        }
        if (step.notice != Notice::Busy) {
            history.result = outcomeName(step.notice);
            history.issue = issue;
            history.submitted = lookup.attempted;
            if (history.received.sameEvent(lookup.offer)) {
                history.disposition = history.result;
                feedback.joined = step.notice == Notice::Joined;
                feedback.panelMissing = step.notice == Notice::PanelMissing;
                if (feedback.joined) feedback.code = {};
            }
        }
        if (step.notice != Notice::JoinDelayed) message(step.notice, step.hunt, issue);
        const bool first = priorStage == Stage::Idle || step.decision == OfferDecision::Busy;
        const auto id = first && frame.remote ? eventLabel(*frame.remote) : lookup.event;
        logHunt(step.hunt, "follow outcome (0x%08X) result=%s total_ms=%llu code=%s reason=%s event=%08X queries=%u attempted=%d",
                static_cast<unsigned>(step.notice), outcomeName(step.notice),
                static_cast<unsigned long long>(first ? 0 : tick - lookup.began),
                issue.code, issue.reason, id, first ? 0 : lookup.totalQueries, !first && lookup.attempted);
    }
    switch (step.action) {
    case Action::Inspect:
        if (step.decision == OfferDecision::Reselected)
            logHunt(step.hunt, "offer accepted reason=reselected event=%08X", eventLabel(*frame.remote));
        lookup = {};
        lookup.offer = *frame.remote;
        if (feedback.waiting) {
            purpleMessage(localChat(), "[helpxdx-together] 已恢复空闲，正在尝试跟随所长接取救援任务。");
            feedback.code = {};
        }
        feedback.waiting = feedback.joined = feedback.panelMissing = false;
        history.disposition = "checking";
        history.attempted = step.hunt;
        history.attemptEvent = eventLabel(lookup.offer);
        history.result = "checking";
        history.issue = {};
        history.submitted = false;
        lookup.hunt = step.hunt;
        lookup.event = eventLabel(*frame.remote);
        lookup.resident = residentBeforeOffer();
        if (lookup.resident.party != party || lookup.resident.hunter != hunter)
            lookup.resident = {};
        lookup.began = lookup.lastProgress = tick;
        lookup.initialBackCount = backPulseCount();
        if constexpr (verboseTrace) logHunt(step.hunt, "checking exact SOS room");
        lookup.deferred = frame.residual;
        if (lookup.deferred) traceCheck("previous request still pending");
        else request(step.hunt, tick);
        reportReadiness(step.hunt, local, "hunter ready");
        logObservation(step.hunt, tick, lookup.resident.window != 0);
        logMenuSnapshot(step.hunt, manager);
        if constexpr (verboseTrace) {
            if (lookup.resident.window) {
                logHunt(step.hunt, "SOS check - stable save UI observed before offer");
            } else {
                logHunt(step.hunt, "SOS check - no stable save UI before offer");
                logHunt(step.hunt, "%s", observationReason());
            }
        }
        {
            MenuDetail detail{};
            if (menuState(manager, &detail, &lookup.resident) == Menu::Wait) protectionChanged(detail);
        }
        break;
    case Action::Recheck:
        // Same room and invitation. Preserve the original inspection deadline,
        // save/standby guards and query budget, discard the old authorization.
        cancelBack();
        lookup.hunt = step.hunt;
        lookup.offer = *frame.remote;
        history.attempted = step.hunt;
        lookup.allowed = false;
        lookup.record.reset();
        lookup.received = 0;
        lookup.startChanged = true;
        if (!lookup.saveChanged && !lookup.prepareChanged && !lookup.deferred) {
            lookup.issue = issues::StartChanged;
            traceCheck("waiting to verify corrected room stamp");
            lookup.mismatchQuery = lookup.totalQueries;
            lookup.requeryPending = true;
        }
        break;
    case Action::CloseMenu:
        ++lookup.backRequests;
        requestBack(lookup.resident, lookup.backTarget);
        break;
    case Action::Join: {
        const auto ok = submitOnce(party, step.hunt, net, q);
        lookup.refused = !ok && nativeFailure() == NativeFailure::NotQueued;
        // Eligibility can rebuild the GUI between inspection and the final check.
        // Retry only if nothing has been registered or sent. Keep the first deadline.
        if (!ok && !lookup.attempted && !requestPending() &&
            nativeFailure() == NativeFailure::ScreenMissing) {
            const auto selection = findSelection(singleton(gui));
            lookup.waitingForScreen = true;
            lookup.issue = selectionIssue(selection);
            follower.deferSubmission();
            logSelection(step.hunt, "deferred", selection, tick - lookup.began);
        } else {
            follower.submitted(ok);
            history.submitted = lookup.attempted;
            history.result = ok ? "queued" : "refused";
            history.issue = lookup.issue;
            history.disposition = history.result;
        }
        break;
    }
    default: break;
    }
    if (priorStage != Stage::Idle && follower.stage() == Stage::Idle) {
        history.queryResult(tick - lookup.requested >= 1500 ? "timeout" : "interrupted", tick);
        steam.clearQuery();
        lookup.record.reset();
        lookup.allowed = false;
        lookup.resident = {};
    }
}

} // namespace together::mhw
