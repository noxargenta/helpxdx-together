#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace together {

using Id = std::uint64_t;
using Ms = std::uint64_t;
using Seconds = std::uint32_t;

enum class Command { Other, On, Off, Status, Removed };
inline constexpr Ms lookupTimeout = 10000;
inline constexpr Ms joinTimeout = 30000;
Command parseCommand(std::string_view text) noexcept;

struct Party {
    Id hall{};
    Id owner{};
    Id me{};
    bool valid() const noexcept;
    bool isHost() const noexcept { return valid() && me == owner; }
    bool operator==(const Party&) const = default;
};

struct Hunt {
    Id room{};
    Id started{};
    std::uint32_t number{};
    bool valid() const noexcept;
    bool operator==(const Hunt&) const = default;
};

struct Offer {
    Id hall{};
    Id owner{};
    Hunt hunt{};
    // HX1 fields are ordered by the host only. A receiver needs no clock.
    Seconds issued{};
    Seconds pulse{};
    bool valid(const Party& party, Seconds = 0) const noexcept;
    bool sameRoomQuest(const Offer& other) const noexcept;
    bool sameEvent(const Offer& other) const noexcept;
    bool operator==(const Offer&) const = default;
};

// Only a member's own Steam lobby metadata can be published. Text never goes to chat.
inline constexpr char channel[] = "helpxdx.together.v1";
using Wire = std::array<char, 92>;
Wire encode(const Offer& offer) noexcept;
std::optional<Offer> decode(std::string_view value) noexcept;

enum class Notice { None, Boot, On, Off, Busy, Expired, Full, Failed, Joined, Unavailable,
                    PanelMissing, JoinDelayed, Residual };
enum class Action { None, Inspect, Recheck, CloseMenu, Join };
enum class Stage { Idle, Inspecting, Submitted };
enum class Check { Pending, Menu, Ready, Unavailable };

struct Frame {
    Party party{};
    Seconds now{};
    Ms tick{};
    std::optional<Offer> remote{};
    bool idle{};
    Check check{};
    bool joined{};
    bool failed{};
    bool panelMissing{};
    bool delayed{};
    bool residual{};
    bool ineligible{};
};

enum class OfferDecision { None, Older, InProgress, Busy, Reselected, Ineligible, RetryDelay };

struct Step {
    Action action{};
    Notice notice{};
    Hunt hunt{};
    OfferDecision decision{};
};

class Follower {
public:
    bool enabled() const noexcept { return enabled_; }
    Stage stage() const noexcept { return stage_; }
    Hunt target() const noexcept { return active_.hunt; }
    bool tracking(const Offer& offer) const noexcept {
        return active_.sameEvent(offer) && active_.hunt.started == offer.hunt.started;
    }
    bool ineligible(const Offer& offer) const noexcept;
    Notice command(Command cmd) noexcept;
    Step update(const Frame& frame) noexcept;
    void submitted(bool ok) noexcept;
    // Only before any game request or listener has been installed.
    void deferSubmission() noexcept {
        if (stage_ == Stage::Submitted && !rejected_) stage_ = Stage::Inspecting;
    }
private:
    struct Attempt {
        Offer offer{};
        Ms retryAt{};
        bool ineligible{};
    };
    Attempt* previous(const Offer& offer) noexcept;
    Step failed(const Frame& frame, Notice result) noexcept;
    Step finish(Notice result) noexcept;
    bool enabled_ = true;
    bool rejected_{};
    Party party_{};
    Stage stage_{};
    Offer active_{};
    Ms since_{};
    Ms nextClose_{};
    Seconds latestIssued_{};
    std::array<Attempt, 64> history_{};
    unsigned cursor_{};
};

class Leader {
public:
    // Called on the original SOS join path only. Publish after the game confirms membership.
    void selected(const Party& party, Hunt hunt, Ms tick) noexcept;
    struct Change {
        bool send{};
        Wire value{};
    };
    Change update(const Party& party, Seconds now, Ms tick, bool enabled,
                  bool inTarget, bool cancelled, Id verifiedStart = 0) noexcept;
    bool publishing() const noexcept { return published_.valid(); }
    bool publicationDue(Ms tick) const noexcept;
    Hunt target() const noexcept { return publishing() ? published_ : selection_; }
    bool matchesSelection(Hunt hunt) const noexcept {
        return hunt == selection_ || (publishing() && hunt == published_);
    }
private:
    Party party_{};
    Hunt selection_{};
    Hunt published_{};
    Ms publishedAt_{}, lastSent_{};
    Seconds issued_{}; // Keep the most recent serial across clears.
};

} // namespace together
