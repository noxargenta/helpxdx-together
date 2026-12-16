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

constexpr Ms heartbeatInterval = 1000;
// Leave room for the unchanged 3 s save-window sample between attempts.
constexpr Ms retryDelay = 4500;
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
    if (text == "cancel" || text == "reset") return Command::Removed;
    return Command::Other;
}

bool Party::valid() const noexcept {
    return steamLobby(hall) && individual(owner) && individual(me);
}

bool Hunt::valid() const noexcept {
    return steamLobby(room) && started != 0 && number > 0 && number <= 0x7fffffff;
}

bool Offer::valid(const Party& party, Seconds) const noexcept {
    return party.valid() && !party.isHost() && party.hall == hall && party.owner == owner &&
           hunt.valid() && hunt.room != hall && issued;
}

bool Offer::sameRoomQuest(const Offer& other) const noexcept {
    return hall == other.hall && owner == other.owner &&
           hunt.room == other.hunt.room && hunt.number == other.hunt.number;
}

bool Offer::sameEvent(const Offer& other) const noexcept {
    // A corrected room stamp does not mean the host selected the quest again.
    return sameRoomQuest(other) && issued == other.issued;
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
    enabled_ = cmd == Command::On;
    if (!enabled_ && stage_ == Stage::Inspecting) finish(Notice::None);
    return enabled_ ? Notice::On : Notice::Off;
}

Follower::Attempt* Follower::previous(const Offer& offer) noexcept {
    for (auto& old : history_)
        if (old.offer.sameRoomQuest(offer)) return &old;
    return nullptr;
}

bool Follower::ineligible(const Offer& offer) const noexcept {
    for (const auto& old : history_)
        if (old.ineligible && old.offer.sameEvent(offer)) return true;
    return false;
}

Step Follower::failed(const Frame& frame, Notice result) noexcept {
    // Bind the result to the request, even if a new broadcast is now visible.
    if (auto old = previous(active_)) {
        old->ineligible = frame.ineligible;
        old->retryAt = frame.tick + retryDelay;
    }
    return finish(result);
}

Step Follower::finish(Notice result) noexcept {
    Step s{Action::None, result, active_.hunt};
    active_ = {};
    stage_ = Stage::Idle;
    rejected_ = false;
    return s;
}

void Follower::submitted(bool ok) noexcept {
    if (stage_ != Stage::Submitted) return;
    rejected_ = !ok;
}

Step Follower::update(const Frame& f) noexcept {
    const bool valid = f.remote && f.remote->valid(f.party);
    if (party_ != f.party) {
        finish(Notice::None);
        party_ = f.party;
        latestIssued_ = 0;
    }
    const bool older = valid && f.remote->issued < latestIssued_;
    if (valid && !older) latestIssued_ = f.remote->issued;
    // A command can stop new attempts, but cannot resolve a committed request.
    if (stage_ == Stage::Submitted) {
        const bool another = valid && !active_.sameEvent(*f.remote);
        Step result{};
        if (f.joined) result = finish(Notice::Joined);
        else if (f.panelMissing) result = finish(Notice::PanelMissing);
        else if (rejected_ || f.failed) result = failed(f, Notice::Failed);
        else if (f.delayed) result = finish(Notice::JoinDelayed);
        if (another) result.decision = older ? OfferDecision::Older : OfferDecision::InProgress;
        return result;
    }
    if (!enabled_) return {};
    if (stage_ == Stage::Inspecting) {
        // Never authorize a lookup or submission using a delayed older offer.
        // Give the current signal a chance to return within its original limit.
        if (older && f.tick - since_ < lookupTimeout && f.idle)
            return {Action::None, Notice::None, {}, OfferDecision::Older};
        if (valid && !active_.sameEvent(*f.remote) && !f.idle) {
            finish(Notice::None);
            return {Action::None, Notice::Busy, f.remote->hunt, OfferDecision::Busy};
        }
        if (!valid || !active_.sameEvent(*f.remote))
            return finish(Notice::Expired);
        if (!f.idle) return finish(Notice::Busy);
        if (f.tick - since_ >= lookupTimeout) return failed(f, Notice::Expired);
        if (!tracking(*f.remote)) {
            // Do not consume a Ready result obtained for the prior stamp.
            active_ = *f.remote;
            return {Action::Recheck, Notice::None, active_.hunt};
        }
        if (f.residual) return {};
        switch (f.check) {
        case Check::Pending: return {};
        case Check::Unavailable: return failed(f, Notice::Unavailable);
        case Check::Menu:
            if (f.tick < nextClose_) return {};
            nextClose_ = f.tick + 220;
            return {Action::CloseMenu, Notice::None, active_.hunt};
        case Check::Ready:
            stage_ = Stage::Submitted;
            return {Action::Join, Notice::None, active_.hunt};
        }
    }
    if (!valid) return {};
    if (older) return {Action::None, Notice::None, {}, OfferDecision::Older};
    auto old = previous(*f.remote);
    if (old && f.remote->issued < old->offer.issued)
        return {Action::None, Notice::None, {}, OfferDecision::Older};
    const bool reselected = old && old->offer.issued != f.remote->issued;
    if (old && !reselected && old->ineligible)
        return {Action::None, Notice::None, {}, OfferDecision::Ineligible};
    if (!f.idle) return {Action::None, Notice::Busy, f.remote->hunt, OfferDecision::Busy};
    if (old && !reselected && f.tick < old->retryAt)
        return {Action::None, Notice::None, {}, OfferDecision::RetryDelay};
    if (!old) old = &history_[cursor_++ % history_.size()];
    *old = {*f.remote};
    active_ = *f.remote;
    stage_ = Stage::Inspecting;
    since_ = f.tick;
    nextClose_ = 0;
    return {Action::Inspect, Notice::None, active_.hunt,
            reselected ? OfferDecision::Reselected : OfferDecision::None};
}

void Leader::selected(const Party& party, Hunt hunt, Ms) noexcept {
    if (!party.isHost() || !hunt.valid() || party.hall == hunt.room) return;
    if (party == party_ && matchesSelection(hunt)) return;
    party_ = party;
    selection_ = hunt;
    published_ = {};
}

bool Leader::publicationDue(Ms tick) const noexcept {
    return !publishing() || tick - lastSent_ >= heartbeatInterval;
}

Leader::Change Leader::update(const Party& party, Seconds now, Ms tick, bool enabled,
                              bool inTarget, bool cancelled, Id verifiedStart) noexcept {
    const bool sameParty = party_.isHost() && party_ == party;
    if (!enabled || !sameParty || cancelled || (publishing() && !inTarget)) {
        const bool clear = publishing() && party_.hall == party.hall && party_.me == party.me;
        party_ = {};
        selection_ = published_ = {};
        return {clear, {}};
    }
    if (!inTarget || !selection_.valid() || !publicationDue(tick)) return {};
    if (!publishing()) {
        // Preserve HX1's epoch-shaped serial when possible. The host can also
        // reselect in the same second or while Steam time is zero or regresses.
        issued_ = now > issued_ ? now : issued_ + 1;
        publishedAt_ = tick;
        published_ = selection_;
    }
    // The room cache can catch up after approval. A missing or invalid
    // record must not undo an earlier correction or create a new invitation.
    if (verifiedStart) published_.started = verifiedStart;
    lastSent_ = tick;
    const auto pulse = issued_ + static_cast<Seconds>((tick - publishedAt_) / 1000);
    return {true, encode({party.hall, party.owner, published_, issued_, pulse})};
}

} // namespace together
