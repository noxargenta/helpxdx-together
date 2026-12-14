#pragma once

#include "game.hpp"

namespace together::mhw {
// net_state, quest_flag and the list cursor can persist in an empty hall.
// They are useful in diagnostics only.
struct Readiness {
    unsigned zone{};
    bool town{}, hall{}, questRoom{};
    int questState{};
    bool selected{}, rowSelected{}, special{}, pending{};
    unsigned questFlag{};
    int networkState{-1};
    bool hasQuest() const noexcept { return questState || selected || special; }
    bool ready() const noexcept {
        return town && hall && !hasQuest() && !pending && !questRoom;
    }
    const char* reason() const noexcept {
        if (!town) return "outside_town";
        if (!hall) return "hall_offline";
        if (hasQuest()) return "existing_quest";
        if (pending) return "join_pending";
        if (questRoom) return "quest_room";
        return "clear";
    }
};
Readiness readiness(Address net, Address q) noexcept;
} // namespace together::mhw
