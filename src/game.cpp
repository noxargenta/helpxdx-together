#include "game.hpp"
#include "diagnostics.hpp"
#include "readiness.hpp"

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
std::optional<Offer> lastOffer;

struct Event {
    Command cmd{};
    Id hall{};
    Hunt hunt{};
    unsigned statusId{};
    Ms receivedAt{};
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
    bool deferred{}, delayed{};
    Ms lastGuard{};
    char lastReason[176]{};
    std::optional<QuestRecord> record{};
} lookup;

void traceCheck(const char* reason, const MenuDetail* detail = nullptr) {
    if constexpr (!verboseTrace) {
        if (std::strcmp(lookup.lastReason, reason) != 0)
            std::snprintf(lookup.lastReason, sizeof(lookup.lastReason), "%s", reason);
        return;
    }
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
    if (!features.frames) return "主循环不可用，当前仅提供诊断。";
    if (!features.host && !features.follow) return "带队和跟随暂不可用，请查看日志。";
    if (!features.follow) return "可带队，自动跟随受限。";
    if (!features.host) return "可跟随，所长带队受限。";
    return "";
}

void message(Notice n, Hunt hunt = {}) {
    const auto channelManager = localChat();
    if (n == Notice::None) return;
    char text[368]{};
    const char* body{};
    switch (n) {
    case Notice::Boot: case Notice::On: break;
    case Notice::Off: body = "自动跟随已关闭，输入 /helpxdx on 开启。"; break;
    case Notice::Busy: body = "已有任务或当前无法接取，已跳过本次救援。"; break;
    case Notice::Expired: body = "所长已取消或本次跟随已过期。"; break;
    case Notice::Full: body = "跟随失败，救援任务人数已满。"; break;
    case Notice::Unavailable: body = "跟随失败，无法核实救援场次或不满足参加条件。"; break;
    case Notice::Failed: body = "跟随失败，请查看游戏的任务状态。"; break;
    case Notice::JoinDelayed: body = "进房超过 30 秒，仍在等待确认。未自动取消，可输入 /helpxdx status 查看。"; break;
    case Notice::ResetAvailable: body = "进房超过 30 秒。如要放弃本次请求，请输入 /helpxdx reset。"; break;
    case Notice::ResetRequested: body = "已请求游戏取消本次未进房的跟随，等待确认。"; break;
    case Notice::ResetDone: body = "已确认上次跟随请求清除，可以跟随下一场。"; break;
    case Notice::ResetIdle: body = "已重置插件的查房状态，未改动游戏任务。"; break;
    case Notice::ResetRefused: body = "未能确认可重置的跟随请求，未取消任务。请查看 /helpxdx status。"; break;
    case Notice::ResetUnconfirmed: body = "未确认请求已清除，请查看原版任务状态和 /helpxdx status。"; break;
    case Notice::Residual: body = "上次进房请求尚未结束，已跳过本次救援。"; break;
    case Notice::PanelMissing:
        body = canOfferCancel() ? "已加入救援房，待命面板未确认。如需取消本次跟随，请输入 /helpxdx cancel。" :
            "待命面板和接取回调未确认，请输入 /helpxdx status 检查。";
        break;
    case Notice::CancelRequested: body = "已向游戏请求取消本次跟随，等待确认。"; break;
    case Notice::Cancelled: body = "本次跟随任务已取消。"; break;
    case Notice::CancelUnconfirmed: body = "未确认任务已取消，请查看任务状态并输入 /helpxdx status。"; break;
    case Notice::CancelRefused: body = "当前无法安全取消本次跟随，请查看任务状态或使用原版取消。"; break;
    case Notice::Joined:
        if (!channelManager || !formatJoined(text, sizeof(text), hunt.number))
            body = "已跟随所长接取救援任务，请自行确认出发。";
        break;
    default: return;
    }
    if (n == Notice::Boot || n == Notice::On) {
        const char* hint = features.commands ? (n == Notice::Boot ? "，输入 /helpxdx off 关闭。" : "。") :
            "，聊天指令不可用，请查看日志。";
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
    const char* info = !party.valid() ? "等待集会所确认" :
        !s.town ? "不在据点" :
        s.questRoom && s.hasQuest() && windows.prepareActive() ? "已有任务，待命面板已激活" :
        s.questRoom && s.hasQuest() ? "已进任务房，待命面板未确认" :
        resetAvailable(net, q, party, tick) ? "未进房，如要放弃可用 /helpxdx reset" :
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
        if (diagnose) traceCheck(size.empty() ? "missing BinarySize" : "unexpected BinarySize");
        return {};
    }
    const auto binary = steam.field(room, "BinaryData");
    const auto record = parseRecord("253", binary);
    if (diagnose && !record) traceCheck(binary.empty() ? "missing BinaryData" : "invalid BinaryData");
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

void publish(const Party& party, Seconds now, Ms tick, bool joined, bool cancelled) {
    const auto hunt = leader.target();
    if (!hunt.valid()) return;
    // standby() has confirmed the selected quest number and exact room. Read
    // that room only, without starting a Steam query or delaying the broadcast.
    std::optional<QuestRecord> firstRoom;
    Id verifiedStart{};
    if (joined && !cancelled && !leader.publishing() && party.isHost() && follower.enabled() && now) {
        firstRoom = readTarget(hunt.room);
        if (firstRoom) {
            const Hunt joinedHunt{hunt.room, firstRoom->start(), hunt.number};
            const auto match = firstRoom->verify(joinedHunt);
            if (match == Check::Ready) verifiedStart = joinedHunt.started;
        }
    }
    const auto change = leader.update(party, now, tick, follower.enabled(), joined, cancelled, verifiedStart);
    const auto elapsed = static_cast<unsigned long long>(tick - selectedAt);
    if (!leader.target().valid()) {
        const char* reason = !follower.enabled() ? "disabled" : !party.isHost() ? "hall_changed" :
            cancelled ? "cancelled_or_replaced" : !now ? "no_server_time" :
            joined ? "broadcast_expired" : change.send ? "left_standby" : "confirmation_timeout";
        logHunt(hunt, "host stopped reason=%s elapsed_ms=%llu", reason, elapsed);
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
    if (verboseTraceEnabled() && offer && offer->pulse == offer->issued) {
        const char* source = !firstRoom ? "list_missing_cache" : !verifiedStart ? "list_invalid_cache" :
            hunt == outgoing ? "room_match" : "room_corrected";
        logHunt(outgoing, "host identity source=%s listed_sos=%08X event=%08X",
                source, huntLabel(hunt), eventLabel(*offer));
        roomSnapshot("host", hunt, firstRoom);
    }
    if (!steam.write(party, change.value)) {
        logHunt(outgoing, "member data unavailable elapsed_ms=%llu", elapsed);
    } else if (!change.value[0]) {
        if constexpr (verboseTrace) logHunt(hunt, "host cleared SOS");
    } else if (offer) {
        const auto age = offer->pulse - offer->issued;
        if (age == 0)
            logHunt(outgoing, "host published SOS selection_to_publish_ms=%llu event=%08X", elapsed, eventLabel(*offer));
        else if (verboseTraceEnabled() && age % 5 == 0) {
            logHunt(outgoing, "host heartbeat age_s=%u event=%08X", age, eventLabel(*offer));
            roomSnapshot("host", outgoing, readTarget(outgoing.room));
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
    if constexpr (verboseTrace) logHunt(hunt, "Steam room query attempt=%u total=%u refresh=%d sent=%d elapsed_ms=%llu",
            lookup.tries, lookup.totalQueries, lookup.refreshing, lookup.querySent,
            static_cast<unsigned long long>(now - lookup.began));
}

Check inspect(Address q, Hunt target, Ms tick) {
    if (tick - lookup.lastCheck < 65) return Check::Pending;
    lookup.lastCheck = tick;
    if (lookup.requeryPending) {
        request(target, tick);
        return tick - lookup.requested < 1500 ? Check::Pending : Check::Unavailable;
    }
    const bool fresh = steam.fresh(target.room);
    if (!fresh) {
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
            traceCheck("SOS start time changed");
            if (lookup.mismatchQuery != lookup.totalQueries) {
                lookup.mismatchQuery = lookup.totalQueries;
                roomSnapshot("follower", target, record);
            }
            lookup.startChanged = true;
            lookup.received = 0;
            lookup.allowed = false;
        } else if (record) {
            traceCheck(record->number() != target.number ? "quest number changed" :
                       "invalid room members or quest fields");
        }
        const bool retry = differentStart ? canRecheckStart(tick)
                                          : lookup.tries < 3 && tick - lookup.requested >= 900;
        if (retry) request(target, tick);
        return tick - lookup.requested < 1500 ? Check::Pending : Check::Unavailable;
    }
    if (lookup.startChanged) {
        roomSnapshot("follower", target, record);
        lookup.startChanged = false;
    }
    const auto occupancy = (record->capacity() << 8) | record->members();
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
        traceCheck(detail.name.empty() ? "GUI list unavailable" : "waiting for window", &detail);
        return Check::Pending;
    case Menu::None:
        cancelBack();
        break;
    }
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
        traceCheck("hall or hunter changed before submit");
        return false;
    }
    auto latest = steam.read(current);
    if (!latest || !latest->valid(current, steam.now()) || latest->hunt != hunt || !follower.tracking(*latest)) {
        traceCheck("offer changed before submit");
        return false;
    }
    if (!steam.fresh(hunt.room)) {
        traceCheck("room data invalidated before submit");
        return false;
    }
    const auto verified = readTarget(hunt.room, true);
    if (!verified) return false;
    MenuDetail detail{};
    if (menuState(singleton(gui), &detail, &lookup.resident) != Menu::None) {
        traceCheck("window opened before submit", &detail);
        logMenuSnapshot(hunt, singleton(gui));
        return false;
    }
    const bool ok = submit(net, q, hunt, *verified, lookup.resident, party, lookup.attempted);
    if (!ok) traceCheck("native submit declined");
    return ok;
}

// A call may fail either before the listener exists or after the game has
// queued the join. In the latter case keep observing it. Never submit twice.
bool submitOnce(const Party& party, Hunt hunt, Address net, Address q) {
    __try { return confirm(party, hunt, net, q); }
    __except (onFault(GetExceptionCode())) {
        const bool pending = requestPending();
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
    logHunt({}, "capabilities host=%d follow=%d commands=%d notices=%d main=%d menus=%d reset=%d",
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
    if (cmd == Command::Cancel || cmd == Command::Reset) event.receivedAt = tickMs();
    if (cmd == Command::Reset) logHunt({}, "command=\"/helpxdx reset\" version=%s", TOGETHER_VERSION);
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
        purpleMessage(localChat(), "[helpxdx-together] " TOGETHER_VERSION " 主循环不可用，当前仅提供诊断。");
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
    inbox.post({Command::Other, at<Id>(net, 0x54228), hunt});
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
    const auto hunter = pl ? at<Address>(pl, 0x50) : Address{};
    const bool inGame = hunter && q && manager;
    if (!inGame) {
        observeMenus({}, 0, tick);
        if (previousInGame) {
            if constexpr (verboseTrace) log("hunter inactive - clearing local follow state");
            if (auto hunt = follower.target(); hunt.valid()) logHunt(hunt, "tracking stopped - hunter inactive");
            if (auto hunt = leader.target(); hunt.valid()) logHunt(hunt, "host stopped reason=hunter_inactive");
            lastOffer.reset();
            cancelBack();
            leader = {};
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
    auto now = party.valid() ? steam.now() : 0;
    const auto watched = features.follow ? observeFollow(net, q, party, tick) : Notice::None;
    if (watched != Notice::None) message(watched, followHunt());
    Event event;
    while (inbox.pop(event)) {
        if (event.cmd == Command::Status) {
            showStatus(party, net, q, manager, tick, event);
            continue;
        }
        if (!features.follow && (event.cmd == Command::Cancel || event.cmd == Command::Reset)) {
            message(event.cmd == Command::Cancel ? Notice::CancelRefused : Notice::ResetRefused);
            continue;
        }
        if (event.cmd == Command::Cancel) {
            message(cancelFollow(net, q, party, tick, event.receivedAt));
            continue;
        }
        if (event.cmd == Command::Reset) {
            if (event.receivedAt <= tick && tick - event.receivedAt <= 2000 &&
                follower.stage() == Stage::Idle && !leader.target().valid() && !followHunt().valid() &&
                idle(net, q) && !residualRequest(net, q, party, tick)) {
                cancelBack();
                lookup = {};
                steam.clearQuery();
                lastOffer.reset();
                log("manual reset idle scope=plugin game_writes=0");
                message(Notice::ResetIdle);
            } else {
                message(resetFollow(net, q, party, tick, event.receivedAt));
            }
            continue;
        }
        if (event.cmd != Command::Other) {
            if (event.cmd == Command::Off && follower.target().valid())
                logHunt(follower.target(), "tracking stopped - command off submitted=%d",
                        follower.stage() == Stage::Submitted);
            const auto notice = follower.command(event.cmd);
            if (!follower.enabled()) lastOffer.reset();
            if (!startup.done && !follower.enabled()) {
                startup.done = true;
                if constexpr (verboseTrace) log("startup notice superseded by off command");
            }
            if (!follower.enabled()) publish(party, now, tick, false, true);
            message(notice);
            log(follower.enabled() ? "enabled" : "disabled locally");
        } else if (features.host && follower.enabled() && party.isHost() && event.hall == party.hall) {
            const bool repeat = leader.matchesSelection(event.hunt);
            if (leader.target().valid() && !repeat)
                publish(party, now, tick, false, true);
            leader.selected(party, event.hunt, tick);
            if (!repeat) selectedAt = hostLastReport = tick;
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
        bool cancelled = at<int>(q, 0x54) != 1 || currentNumber(q) != chosen.number;
        publish(party, now, tick, standby(net, q, chosen), cancelled);
    }

    if (!features.follow) return;
    const auto target = follower.target();
    const auto delayedBefore = joinDelayed();
    const auto pendingHunt = followHunt();
    const auto progress = pollJoin(net, q, tick, party);
    if (progress == JoinProgress::Delayed)
        message(resetAvailable(net, q, party, tick) ? Notice::ResetAvailable : Notice::JoinDelayed);
    if (delayedBefore && progress == JoinProgress::Failed) {
        logHunt(pendingHunt, "recovery watch ended without standby");
        if (party.valid() && !party.isHost() && !inSession(net, 0) && inTown() &&
            at<int>(q, 0x54) == 1 && currentNumber(q) == pendingHunt.number)
            message(Notice::ResetUnconfirmed);
    }
    // Switching off stops new offers. Keep feedback for an already queued
    // native request even after the offer state machine has gone idle.
    if (follower.stage() != Stage::Submitted &&
        (progress == JoinProgress::Ready || progress == JoinProgress::Unconfirmed)) {
        const auto result = progress == JoinProgress::Ready ? Notice::Joined : Notice::PanelMissing;
        logHunt(followHunt(), "%s result=%s", lookup.delayed ? "late join" : "submitted before switch",
                outcomeName(result));
        message(result, followHunt());
    }
    Frame frame{party, now, tick};
    const bool listening = follower.enabled() && party.valid() && !party.isHost();
    if (listening) frame.remote = steam.read(party);
    const auto local = listening ? readiness(net, q) : Readiness{};
    frame.idle = local.ready();
    frame.residual = residualRequest(net, q, party, tick);
    const bool newOffer = frame.remote && (!lastOffer || !frame.remote->sameEvent(*lastOffer));
    if (newOffer) {
        const auto& o = *frame.remote;
        logHunt(o.hunt, "follower received SOS valid=%d idle=%d age_s=%lld heartbeat_age_s=%lld event=%08X",
                o.valid(party, now), frame.idle, static_cast<long long>(now) - o.issued,
                static_cast<long long>(now) - o.pulse, eventLabel(o));
    }
    if (verboseTraceEnabled() && lastOffer && !frame.remote) logHunt(lastOffer->hunt, "leader offer no longer visible");
    lastOffer = frame.remote;
    if (!frame.idle) observeMenus({}, 0, tick);
    if (follower.stage() == Stage::Inspecting && frame.remote && follower.tracking(*frame.remote) &&
        frame.remote->valid(party, now) && tick - lookup.began < 10000) {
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
    const auto priorStage = follower.stage();
    const bool inspecting = priorStage == Stage::Inspecting;
    auto step = follower.update(frame);
    if (progress == JoinProgress::Delayed) lookup.delayed = true;
    if (step.notice == Notice::Failed && lookup.attempted && lookup.hunt == step.hunt) {
        // Both a synchronous refusal and a failed callback reach this point.
        // Diagnose capacity only after the game has attempted this exact SOS.
        const auto room = readTarget(step.hunt.room);
        const bool same = room && room->verify(step.hunt) == Check::Ready;
        const bool full = same && room->members() >= room->capacity();
        logHunt(step.hunt, "post-join failure same_room=%d members=%u capacity=%u full=%d",
                same, room ? room->members() : 0u, room ? room->capacity() : 0u, full);
        if (full) step.notice = Notice::Full;
    }
    if (priorStage != Stage::Idle && follower.stage() == Stage::Idle && step.notice == Notice::None)
        logHunt(target, "tracking stopped - hall or role changed submitted=%d", priorStage == Stage::Submitted);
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
        if (step.notice == Notice::Expired) {
            if (!frame.remote) logHunt(target, "SOS stopped - leader message missing");
            else if (frame.remote->hunt != target) logHunt(target, "SOS stopped - leader target changed");
            else if (!frame.remote->valid(party, now))
                logHunt(target, "SOS stopped - stale heartbeat or offer age_s=%lld heartbeat_age_s=%lld",
                        static_cast<long long>(now) - frame.remote->issued,
                        static_cast<long long>(now) - frame.remote->pulse);
            else if (tick - lookup.began >= 10000) {
                logHunt(target, "SOS stopped - local check timeout last=%s",
                        lookup.lastReason[0] ? lookup.lastReason : "pending");
                reportReadiness(target, local, "hunter at timeout");
                logMenuSnapshot(target, manager);
            }
            else logHunt(target, "SOS stopped - leader offer replaced");
        }
        if (step.notice == Notice::Busy) {
            reportReadiness(step.hunt, local, "hunter busy");
        }
        if (step.notice == Notice::Expired && frame.residual) step.notice = Notice::Residual;
        if (step.notice != Notice::JoinDelayed) message(step.notice, step.hunt);
        logHunt(step.hunt, "follow outcome (0x%08X) result=%s total_ms=%llu",
                static_cast<unsigned>(step.notice), outcomeName(step.notice),
                static_cast<unsigned long long>(priorStage == Stage::Idle ? 0 : tick - lookup.began));
    }
    switch (step.action) {
    case Action::Inspect:
        if (step.decision == OfferDecision::Reselected)
            logHunt(step.hunt, "offer accepted reason=reselected event=%08X", eventLabel(*frame.remote));
        lookup = {};
        lookup.hunt = step.hunt;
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
    case Action::CloseMenu:
        ++lookup.backRequests;
        requestBack(lookup.resident, lookup.backTarget);
        break;
    case Action::Join: follower.submitted(submitOnce(party, step.hunt, net, q)); break;
    default: break;
    }
    if (priorStage != Stage::Idle && follower.stage() == Stage::Idle) {
        steam.clearQuery();
        lookup.record.reset();
        lookup.allowed = false;
        lookup.resident = {};
    }
}

} // namespace together::mhw
