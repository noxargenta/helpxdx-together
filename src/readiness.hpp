#pragma once

#include "game.hpp"

namespace together::mhw {
// Snapshot of the same checks used immediately before a native submission.
// Unknown network states are only retryable while the original offer is live.
struct Readiness {
    unsigned zone{};
    bool town{}, hall{}, questRoom{};
    int questState{};
    bool selected{}, rowSelected{}, special{}, pending{};
    unsigned questFlag{};
    int networkState{-1};
    bool operator==(const Readiness&) const = default;

    bool hasQuest() const noexcept { return questState || selected || special; }
    bool canWait() const noexcept {
        return town && hall && !hasQuest() && !pending;
    }
    bool ready() const noexcept {
        // The list cursor can outlive its menu. Log it without treating it as a quest.
        return canWait() && !questRoom && !questFlag && networkState == -1;
    }
    const char* reason() const noexcept {
        if (!town) return "outside_town";
        if (!hall) return "hall_offline";
        if (hasQuest()) return "existing_quest";
        if (pending) return "join_pending";
        if (questRoom) return "quest_room";
        if (questFlag) return "quest_flag";
        if (networkState != -1) return "network_state";
        return "clear";
    }
};
Readiness readiness(Address net, Address q) noexcept;
} // namespace together::mhw
