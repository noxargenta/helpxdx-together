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

bool Offer::sameTarget(const Offer& other) const noexcept {
    return hall == other.hall && owner == other.owner && hunt == other.hunt;
}

bool Offer::sameEvent(const Offer& other) const noexcept {
    return sameTarget(other) && issued == other.issued;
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

Offer* Follower::previous(const Offer& offer) noexcept {
    for (auto& old : history_)
        if (old.sameTarget(offer)) return &old;
    return nullptr;
}

void Follower::consume(const Offer& offer) noexcept {
    if (!offer.issued) return;
    if (auto old = previous(offer)) {
        if (offer.issued > old->issued) *old = offer;
    } else {
        history_[cursor_++ % history_.size()] = offer;
    }
}

Step Follower::finish(Notice result) noexcept {
    Step s{Action::None, result, active_.hunt};
    // Only terminal decisions close an attempt. A temporary wait stays active.
    consume(active_);
    active_ = {};
    stage_ = Stage::Idle;
    rejected_ = false;
    return s;
}

void Follower::submitted(bool ok) noexcept {
    if (stage_ != Stage::Submitted) return;
    if (ok) consume(active_);
    rejected_ = !ok;
}

Step Follower::update(const Frame& f) noexcept {
    const bool valid = f.remote && f.remote->valid(f.party, f.now);
    if (party_ != f.party) latestIssued_ = 0;
    const bool older = valid && f.remote->issued < latestIssued_;
    if (valid && !older) latestIssued_ = f.remote->issued;
    const auto last = visible_;
    if (!older) visible_ = valid ? *f.remote : Offer{};
    if (party_ != f.party || reset_ || !enabled_ || !f.party.valid() || f.party.isHost()) {
        party_ = f.party;
        reset_ = false;
        if (valid) consume(*f.remote);
        auto result = finish(Notice::None);
        if (valid) result.decision = OfferDecision::PresentOnEntry;
        return result;
    }
    // A pulse never starts a new attempt. During an uninterrupted broadcast,
    // even a changed issue time is insufficient evidence of a new selection.
    const bool continuous = valid && !older && last.sameTarget(*f.remote) && f.remote->issued > last.issued &&
                            f.remote->issued - last.issued < lifetime;
    if (continuous) consume(*f.remote);
    // Once the native request is committed, never issue another join or cancel somebody's quest.
    if (stage_ == Stage::Submitted) {
        const bool another = valid && !active_.sameEvent(*f.remote);
        if (another) consume(*f.remote);
        Step result{};
        if (f.joined) result = finish(Notice::Joined);
        else if (f.panelMissing) result = finish(Notice::PanelMissing);
        else if (rejected_ || f.failed || (!f.waitingPanel && f.tick - since_ >= joinTimeout))
            result = finish(f.check == Check::Full ? Notice::Full : Notice::Failed);
        if (another) result.decision = older ? OfferDecision::Older : OfferDecision::InProgress;
        return result;
    }
    if (stage_ == Stage::Inspecting) {
        // Never authorize a lookup or submission using a delayed older offer.
        // Give the current signal a chance to return within its original limit.
        if (older && f.tick - since_ < lookupTimeout && (f.idle || f.transient))
            return {Action::None, Notice::None, {}, OfferDecision::Older};
        if (valid && !active_.sameEvent(*f.remote) && !f.idle && !f.transient) {
            consume(*f.remote);
            auto result = finish(Notice::Expired);
            result.decision = OfferDecision::Busy;
            return result;
        }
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
    if (!valid) return {};
    if (older) return {Action::None, Notice::None, {}, OfferDecision::Older};
    if (continuous) return {Action::None, Notice::None, {}, OfferDecision::Continuous};
    const auto old = previous(*f.remote);
    if (old && f.remote->issued <= old->issued)
        return {Action::None, Notice::None, {}, f.remote->issued == old->issued ?
                OfferDecision::AlreadyHandled : OfferDecision::Older};
    active_ = *f.remote;
    if (!f.idle && !f.transient) return finish(Notice::Busy);
    stage_ = Stage::Inspecting;
    since_ = f.tick;
    nextClose_ = 0;
    return {Action::Inspect, Notice::None, active_.hunt,
            old ? OfferDecision::Reselected : OfferDecision::None};
}

void Leader::selected(const Party& party, Hunt hunt, Ms tick) noexcept {
    if (!party.isHost() || !hunt.valid() || party.hall == hunt.room) return;
    if (party == party_ && matchesSelection(hunt)) return;
    party_ = party;
    selection_ = hunt;
    published_ = {};
    since_ = tick;
    issued_ = lastPulse_ = 0;
}

Leader::Change Leader::update(const Party& party, Seconds now, Ms tick, bool enabled,
                              bool inTarget, bool cancelled, Id verifiedStart) noexcept {
    bool sameParty = party_.isHost() && party_ == party;
    if (!enabled || !sameParty || cancelled || !now ||
        (issued_ && (!inTarget || now < issued_ || now - issued_ >= lifetime)) ||
        (!issued_ && tick - since_ >= joinTimeout)) {
        bool clear = publishing() && party_.hall == party.hall && party_.me == party.me;
        *this = {};
        return {clear, {}};
    }
    if (!inTarget || !selection_.valid() || now == lastPulse_) return {};
    // Freeze the joined identity when encoding the very first message, even
    // if the write fails. Neither a heartbeat nor a repeated row can revise it.
    if (!publishing()) {
        issued_ = now;
        published_ = selection_;
        if (verifiedStart) published_.started = verifiedStart;
    }
    lastPulse_ = now;
    return {true, encode({party.hall, party.owner, published_, issued_, now})};
}

} // namespace together
