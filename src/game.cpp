#include "game.hpp"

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

struct Event {
    Command cmd{};
    Id hall{};
    Hunt hunt{};
};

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
    Ms requested{};
    Ms received{};
    Ms lastCheck{};
    Ms began{};
    unsigned tries{};
    unsigned totalQueries{};
    unsigned backRequests{};
    unsigned initialBackCount{};
    bool allowed{};
    bool refreshing{};
    bool querySent{};
    Resident resident{};
    bool saveChanged{};
    char lastReason[176]{};
    std::optional<QuestRecord> record{};
} lookup;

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
    log(text);
}

void message(Notice n, Hunt hunt = {}) {
    auto channelManager = singleton(chat);
    if (!channelManager || n == Notice::None) return;
    char text[368]{};
    const char* body{};
    switch (n) {
    case Notice::Boot: body = "自动跟随已开启，输入 /helpxdx off 关闭。"; break;
    case Notice::On: body = "自动跟随已开启。"; break;
    case Notice::Off: body = "自动跟随已关闭，输入 /helpxdx on 开启。"; break;
    case Notice::Busy: body = "已有任务或当前无法接取，已跳过本次救援。"; break;
    case Notice::Expired: body = "所长已取消或本次跟随已过期。"; break;
    case Notice::Full: body = "跟随失败，救援任务人数已满。"; break;
    case Notice::Unavailable: body = "跟随失败，无法核实救援场次或不满足参加条件。"; break;
    case Notice::Failed: body = "跟随失败，请查看游戏的任务状态。"; break;
    case Notice::Joined: {
        const char* name = features.names ? fn<const char* (*)(Address, unsigned, int)>(questName)(
            singleton(quest), hunt.number, 0) : nullptr;
        if (name && name[0] && strnlen(name, 200) < 200) {
            std::snprintf(text, sizeof(text),
                "[helpxdx-together] 已跟随所长接取「%s」，请自行确认出发。", name);
        } else body = "已跟随所长接取救援任务，请自行确认出发。";
        break;
    }
    default: return;
    }
    if (body) std::snprintf(text, sizeof(text), "[helpxdx-together] %s", body);
    const bool important = n == Notice::Boot || n == Notice::On || n == Notice::Off;
    fn<void (*)(Address, const char*, float, int, bool)>(localMessage)(
        channelManager, text, 0.0f, -1, important);
    if (n == Notice::Boot) log("startup notice submitted to local chat");
    else if (important) log("command notice submitted to local chat");
}

Party partyNow(Address net) {
    if (!inSession(net, 1)) return {};
    Party p = steam.party(at<Id>(net, 0x54228));
    if (p.valid() && p.isHost() != fn<bool (*)(Address, unsigned)>(isLeader)(net, 1)) return {};
    return p;
}

void publish(const Party& party, Seconds now, Ms tick, bool joined, bool cancelled) {
    const auto change = leader.update(party, now, tick, follower.enabled(), joined, cancelled);
    if (!change.send) return;
    if (!steam.write(party, change.value)) {
        log("member data unavailable");
    } else if (!change.value[0]) {
        log("host cleared SOS");
    } else if (auto offer = decode(change.value.data()); offer && offer->issued == offer->pulse) {
        log("host published SOS");
    }
}

void request(Hunt hunt, Ms now) {
    lookup.requested = now;
    lookup.received = 0;
    ++lookup.tries;
    ++lookup.totalQueries;
    lookup.querySent = steam.request(hunt.room);
    if (!lookup.querySent) log("Steam room query deferred");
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

Check inspect(Address q, Hunt target, Ms tick) {
    if (tick - lookup.lastCheck < 65) return Check::Pending;
    lookup.lastCheck = tick;
    const bool fresh = steam.fresh(target.room);
    if (!fresh) traceCheck(lookup.querySent ? "waiting for room callback" : "room query rejected");
    const auto record = fresh ? readTarget(target.room, true) : std::nullopt;
    const auto state = record ? record->verify(target) : Check::Unavailable;
    if (state == Check::Unavailable) {
        if (record) {
            if (record->number() != target.number) traceCheck("quest number changed");
            else if (record->start() != target.started) traceCheck("SOS start time changed");
            else traceCheck("invalid room members or quest fields");
        }
        if (tick - lookup.requested >= 900 && lookup.tries < 3) request(target, tick);
        return tick - lookup.requested < 1500 ? Check::Pending : Check::Unavailable;
    }
    if (state == Check::Full) {
        traceCheck("room full");
        return Check::Full;
    }
    if (!lookup.received) {
        lookup.received = tick;
        traceCheck(lookup.refreshing ? "room refreshed" : "room matched");
    }
    if (!lookup.allowed || !lookup.record || lookup.record->data != record->data) {
        if (!eligible(q, *record)) {
            traceCheck("local eligibility check failed");
            return Check::Unavailable;
        }
        lookup.allowed = true;
        lookup.record = record;
        traceCheck("eligibility passed");
    }
    MenuDetail detail{};
    if (lookup.saveChanged) return Check::Pending;
    switch (menuState(singleton(gui), &detail, &lookup.resident)) {
    case Menu::Back:
        if (!features.keyboard) {
            traceCheck("waiting for manual close", &detail);
            return Check::Pending;
        }
        traceCheck("closing menu", &detail);
        return Check::Menu;
    case Menu::Wait:
        if (lookup.resident.window && (detail.name == "uGUICommonSaveLoad" ||
                                       detail.name == "save object changed" ||
                                       detail.name == "save metadata changed")) {
            lookup.saveChanged = true;
            traceCheck("save state changed", &detail);
            return Check::Pending;
        }
        traceCheck(detail.name.empty() ? "GUI list unavailable" : "waiting for window", &detail);
        return Check::Pending;
    case Menu::None: break;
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
    if (!latest || !latest->valid(current, steam.now()) || latest->hunt != hunt) {
        traceCheck("offer changed before submit");
        return false;
    }
    if (!steam.fresh(hunt.room)) {
        traceCheck("room data invalidated before submit");
        return false;
    }
    const auto verified = readTarget(hunt.room, true);
    if (!verified) return false;
    if (menuState(singleton(gui), nullptr, &lookup.resident) != Menu::None) {
        traceCheck("window opened before submit");
        return false;
    }
    const bool ok = submit(net, q, hunt, *verified, lookup.resident);
    if (!ok) traceCheck("native submit declined");
    return ok;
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
        const auto current = singleton(chat);
        if (!window || !current || !inTown()) {
            widget = 0;
            return;
        }
        if (widget != window || channel != current || hunter != playerObject || tick - last > 1500) {
            if (!last) log("hunter active");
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

void command(Command cmd) {
    if (cmd == Command::Off) cancelBack();
    inbox.post({cmd, {}, {}});
}

void observeSelection(Address net, unsigned index) {
    if (!net || net != singleton(network) || !inSession(net, 1) ||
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
        log("main update active");
    }
    if (!steamReady && tick >= retrySteam) {
        steamReady = steam.connect();
        if (steamReady || !retrySteam || lastSteamState != steam.state()) {
            lastSteamState = steam.state();
            log(connectionMessage(lastSteamState));
        }
        retrySteam = tick + 5000;
    }
    const auto hunter = pl ? at<Address>(pl, 0x50) : Address{};
    const bool inGame = hunter && q && manager && singleton(chat);
    if (!inGame) {
        observeMenus({}, 0, tick);
        if (previousInGame) {
            cancelBack();
            leader = {};
            follower.update({});
            lookup = {};
            requestFailed(net, q, tick);
        }
        previousInGame = false;
        previousParty = {};
        startup.widget = 0;
        return;
    }
    previousInGame = true;
    const auto party = steamReady ? partyNow(net) : Party{};
    if (party != previousParty) {
        if (party.valid()) log(party.isHost() ? "hall role - leader" : "hall role - follower");
        else log("hall no longer confirmed");
        previousParty = party;
    }
    auto now = party.valid() ? steam.now() : 0;
    Event event;
    while (inbox.pop(event)) {
        if (event.cmd != Command::Other) {
            const auto notice = follower.command(event.cmd);
            if (!startup.done && !follower.enabled()) {
                startup.done = true;
                log("startup notice superseded by off command");
            }
            if (!follower.enabled()) publish(party, now, tick, false, true);
            message(notice);
            log(follower.enabled() ? "enabled" : "disabled locally");
        } else if (follower.enabled() && party.isHost() && event.hall == party.hall) {
            if (leader.target().valid() && leader.target() != event.hunt)
                publish(party, now, tick, false, true);
            leader.selected(party, event.hunt, tick);
            log("host selected SOS");
        }
    }
    startup.update(hunter, manager, tick);
    const auto chosen = leader.target();
    if (chosen.valid()) {
        bool cancelled = at<int>(q, 0x54) != 1 || currentNumber(q) != chosen.number;
        publish(party, now, tick, standby(net, q, chosen), cancelled);
    }

    const auto target = follower.target();
    const bool failed = requestFailed(net, q, tick);
    Frame frame{party, now, tick};
    if (follower.enabled() && party.valid() && !party.isHost()) frame.remote = steam.read(party);
    frame.idle = follower.enabled() && party.valid() && !party.isHost() && idle(net, q);
    if (!frame.idle) observeMenus({}, 0, tick);
    if (follower.stage() == Stage::Inspecting && frame.idle && frame.remote &&
        frame.remote->hunt == target && frame.remote->valid(party, now)) {
        frame.check = inspect(q, target, tick);
    }
    if (follower.stage() == Stage::Submitted) {
        frame.joined = standby(net, q, target);
        frame.failed = failed;
        if (failed) {
            const auto record = readTarget(target.room);
            if (record && record->verify(target) == Check::Full) frame.check = Check::Full;
        }
    }
    const bool inspecting = follower.stage() == Stage::Inspecting;
    const auto step = follower.update(frame);
    // A consumed broadcast can remain visible while the player is already idle.
    // Do not use the first frame of a new offer to establish the baseline.
    if (frame.idle && !inspecting && follower.stage() == Stage::Idle)
        observeMenus(party, hunter, tick);
    if (follower.stage() != Stage::Inspecting) cancelBack();
    if (inspecting && follower.stage() != Stage::Inspecting) {
        char summary[160]{};
        std::snprintf(summary, sizeof(summary),
            "SOS inspection finished - elapsed_ms=%llu queries=%u back_requests=%u back_pulses=%u",
            static_cast<unsigned long long>(tick - lookup.began), lookup.totalQueries,
            lookup.backRequests, backPulseCount() - lookup.initialBackCount);
        log(summary);
    }
    if (step.notice != Notice::None) {
        if (step.notice == Notice::Expired) {
            if (!frame.remote) log("SOS stopped - leader message missing");
            else if (frame.remote->hunt != target) log("SOS stopped - leader target changed");
            else if (!frame.remote->valid(party, now)) log("SOS stopped - stale heartbeat or offer");
            else if (tick - lookup.began >= 10000) log("SOS stopped - local check timeout");
            else log("SOS stopped - leader offer replaced");
        }
        message(step.notice, step.hunt);
        log("follow outcome", static_cast<unsigned>(step.notice));
    }
    switch (step.action) {
    case Action::Inspect:
        lookup = {};
        lookup.resident = residentBeforeOffer();
        if (lookup.resident.party != party || lookup.resident.hunter != hunter)
            lookup.resident = {};
        lookup.began = tick;
        lookup.initialBackCount = backPulseCount();
        request(step.hunt, tick);
        log("checking exact SOS room");
        if (lookup.resident.window) log("SOS check - stable save UI observed before offer");
        else {
            log("SOS check - no stable save UI before offer");
            log(observationReason());
        }
        break;
    case Action::CloseMenu:
        ++lookup.backRequests;
        requestBack(lookup.resident);
        break;
    case Action::Join: follower.submitted(confirm(party, step.hunt, net, q)); break;
    default: break;
    }
}

} // namespace together::mhw
