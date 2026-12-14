#include "together.hpp"

#include <charconv>

namespace together {
namespace {

bool steamLobby(Id id) noexcept {
    // Public universe, chat account with the lobby bit set and a non-zero account.
    return (id >> 52) == 0x018 && (id & (Id{1} << 50)) && std::uint32_t(id);
}

bool individual(Id id) noexcept {
    return (id >> 32) == 0x01100001 && std::uint32_t(id);
}

constexpr Seconds lifetime = 15;
constexpr Seconds heartbeatLimit = 4;
constexpr Ms joinTimeout = 15000;
constexpr Ms lookupTimeout = 10000;
constexpr char tag[] = "HX1";
constexpr char hex[] = "0123456789abcdef";

template<typename T>
void put(char*& p, T val) noexcept {
    for (int n = int(sizeof(T)) * 8 - 4; n >= 0; n -= 4) *p++ = hex[(val >> n) & 15u];
}

template<typename T>
bool take(const char*& p, T& val) noexcept {
    const char* end = p + sizeof(T) * 2;
    auto result = std::from_chars(p, end, val, 16);
    p = end;
    return result.ec == std::errc{} && result.ptr == end;
}

} // namespace

Command parseCommand(std::string_view text) noexcept {
    auto space = [](char ch) { return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n'; };
    while (!text.empty() && space(text.front())) text.remove_prefix(1);
    while (!text.empty() && space(text.back())) text.remove_suffix(1);
    constexpr std::string_view prefix = "/helpxdx";
    if (!text.starts_with(prefix)) return Command::Other;
    text.remove_prefix(prefix.size());
    if (text.empty() || !space(text.front())) return Command::Other;
    while (!text.empty() && space(text.front())) text.remove_prefix(1);
    if (text == "on") return Command::On;
    if (text == "off") return Command::Off;
    if (text == "status") return Command::Status;
    if (text == "cancel") return Command::Cancel;
    return Command::Other;
}

bool Party::valid() const noexcept {
    return steamLobby(hall) && individual(owner) && individual(me);
}

bool Hunt::valid() const noexcept {
    return steamLobby(room) && started != 0 && number > 0 && number <= 0x7fffffff;
}

bool Offer::valid(const Party& party, Seconds now) const noexcept {
    return party.valid() && !party.isHost() && party.hall == hall && party.owner == owner &&
           hunt.valid() && hunt.room != hall && issued && now &&
           issued <= pulse && pulse - issued <= lifetime &&
           (pulse <= now ? now - pulse <= heartbeatLimit : pulse - now <= 1) &&
           (issued > now || now - issued <= lifetime);
}

bool Offer::sameEvent(const Offer& other) const noexcept {
    return hall == other.hall && owner == other.owner && hunt == other.hunt && issued == other.issued;
}

Wire encode(const Offer& offer) noexcept {
    Wire result{};
    char* p = result.data();
    for (int i = 0; i < 3; ++i) *p++ = tag[i];
    put(p, offer.hall);
    put(p, offer.owner);
    put(p, offer.hunt.room);
    put(p, offer.hunt.started);
    put(p, offer.hunt.number);
    put(p, offer.issued);
    put(p, offer.pulse);
    return result;
}

std::optional<Offer> decode(std::string_view value) noexcept {
    if (value.size() != Wire{}.size() - 1 || !value.starts_with(tag)) return {};
    const char* p = value.data() + 3;
    Offer o{};
    if (!take(p, o.hall) || !take(p, o.owner) || !take(p, o.hunt.room) ||
        !take(p, o.hunt.started) || !take(p, o.hunt.number) ||
        !take(p, o.issued) || !take(p, o.pulse)) return {};
    return o;
}

Notice Follower::command(Command cmd) noexcept {
    if (cmd != Command::On && cmd != Command::Off) return Notice::None;
    bool turnOn = cmd == Command::On;
    if (enabled_ != turnOn) {
        reset_ = true;
        enabled_ = turnOn;
        finish(Notice::None);
    }
    return enabled_ ? Notice::On : Notice::Off;
}

bool Follower::seen(const Hunt& hunt) const noexcept {
    for (const auto& h : history_)
        if (h.room == hunt.room && h.started == hunt.started) return true;
    return false;
}

void Follower::consume(const Hunt& hunt) noexcept {
    if (hunt.valid() && !seen(hunt)) history_[cursor_++ % history_.size()] = hunt;
}

Step Follower::finish(Notice result) noexcept {
    Step s{Action::None, result, active_.hunt};
    // Only terminal decisions close an attempt. A temporary wait stays active.
    consume(active_.hunt);
    active_ = {};
    stage_ = Stage::Idle;
    rejected_ = false;
    return s;
}

void Follower::submitted(bool ok) noexcept {
    if (stage_ != Stage::Submitted) return;
    if (ok) consume(active_.hunt);
    rejected_ = !ok;
}

Step Follower::update(const Frame& f) noexcept {
    bool valid = f.remote && f.remote->valid(f.party, f.now);
    if (party_ != f.party || reset_ || !enabled_ || !f.party.valid() || f.party.isHost()) {
        party_ = f.party;
        reset_ = false;
        if (valid) consume(f.remote->hunt);
        return finish(Notice::None);
    }
    // Once the native request is committed, never issue another join or cancel somebody's quest.
    if (stage_ == Stage::Submitted) {
        if (f.joined) return finish(Notice::Joined);
        if (f.panelMissing) return finish(Notice::PanelMissing);
        if (rejected_ || f.failed || (!f.waitingPanel && f.tick - since_ >= joinTimeout))
            return finish(f.check == Check::Full ? Notice::Full : Notice::Failed);
        return {};
    }
    if (stage_ == Stage::Inspecting) {
        if (!valid || !active_.sameEvent(*f.remote) || f.tick - since_ >= lookupTimeout)
            return finish(Notice::Expired);
        if (!f.idle) return f.transient ? Step{} : finish(Notice::Busy);
        switch (f.check) {
        case Check::Pending: return {};
        case Check::Unavailable: return finish(Notice::Unavailable);
        case Check::Full: return finish(Notice::Full);
        case Check::Menu:
            if (f.tick < nextClose_) return {};
            nextClose_ = f.tick + 220;
            return {Action::CloseMenu, Notice::None, active_.hunt};
        case Check::Ready:
            stage_ = Stage::Submitted;
            since_ = f.tick;
            return {Action::Join, Notice::None, active_.hunt};
        }
    }
    if (!valid || seen(f.remote->hunt)) return {};
    active_ = *f.remote;
    if (!f.idle && !f.transient) return finish(Notice::Busy);
    stage_ = Stage::Inspecting;
    since_ = f.tick;
    nextClose_ = 0;
    return {Action::Inspect, Notice::None, active_.hunt};
}

void Leader::selected(const Party& party, Hunt hunt, Ms tick) noexcept {
    if (!party.isHost() || !hunt.valid() || party.hall == hunt.room) return;
    if (hunt == hunt_ && party == party_) return;
    party_ = party;
    hunt_ = hunt;
    since_ = tick;
    issued_ = lastPulse_ = 0;
}

Leader::Change Leader::update(const Party& party, Seconds now, Ms tick, bool enabled,
                              bool inTarget, bool cancelled) noexcept {
    bool sameParty = party_.isHost() && party_ == party;
    if (!enabled || !sameParty || cancelled || !now ||
        (issued_ && (!inTarget || now < issued_ || now - issued_ >= lifetime)) ||
        (!issued_ && tick - since_ >= joinTimeout)) {
        bool clear = published_ && party_.hall == party.hall && party_.me == party.me;
        *this = {};
        return {clear, {}};
    }
    if (!inTarget || !hunt_.valid() || now == lastPulse_) return {};
    if (!issued_) issued_ = now;
    lastPulse_ = now;
    published_ = true;
    return {true, encode({party.hall, party.owner, hunt_, issued_, now})};
}

} // namespace together
