#pragma once
#include "game.hpp"

#include <cstdarg>
#include <cstdio>

namespace together::mhw {
// Detailed snapshots are only useful to the offline simulation.
#if defined(TOGETHER_SIMULATION) && !defined(TOGETHER_RELEASE_LOG)
inline constexpr bool verboseTrace = true;
#else
inline constexpr bool verboseTrace = false;
#endif

inline bool verboseTraceEnabled() noexcept { return verboseTrace; }

// The same hunt has the same label on each PC, even after a heartbeat.
// Diagnostics only. Matching, joining and de-duplication use the full fields.
inline unsigned huntLabel(Hunt hunt) noexcept {
    unsigned hash = 2166136261u;
    for (Id field : {hunt.room, hunt.started, Id{hunt.number}}) {
        for (int i = 0; i < 8; ++i) {
            hash = (hash ^ static_cast<unsigned char>(field)) * 16777619u;
            field >>= 8;
        }
    }
    return hash;
}

// Offers for a reselected hunt share the SOS label but have different issue times.
inline unsigned eventLabel(const Offer& offer) noexcept {
    auto hash = huntLabel(offer.hunt);
    for (int i = 0; i < 4; ++i)
        hash = (hash ^ static_cast<unsigned char>(offer.issued >> (8 * i))) * 16777619u;
    return hash;
}

inline const char* skipName(OfferDecision decision) noexcept {
    switch (decision) {
    case OfferDecision::PresentOnEntry: return "present_on_entry_or_enable";
    case OfferDecision::AlreadyHandled: return "already_handled";
    case OfferDecision::Older: return "older_broadcast";
    case OfferDecision::InProgress: return "another_follow_in_progress";
    case OfferDecision::Busy: return "busy_during_replacement";
    default: return nullptr;
    }
}

inline void logHunt(Hunt hunt, const char* format, ...) noexcept {
    char line[512]{};
    const int prefix = hunt.valid() ?
        std::snprintf(line, sizeof(line), "sos=%08X quest=%u ", huntLabel(hunt), hunt.number) :
        std::snprintf(line, sizeof(line), "status ");
    if (prefix < 0 || static_cast<std::size_t>(prefix) >= sizeof(line)) return;
    std::va_list args;
    va_start(args, format);
    std::vsnprintf(line + prefix, sizeof(line) - prefix, format, args);
    va_end(args);
    log(line);
}

inline const char* outcomeName(Notice value) noexcept {
    switch (value) {
    case Notice::Busy: return "busy";
    case Notice::Expired: return "expired";
    case Notice::Full: return "full";
    case Notice::Failed: return "join_failed";
    case Notice::JoinDelayed: return "join_delayed";
    case Notice::Residual: return "previous_request_pending";
    case Notice::Joined: return "standby";
    case Notice::PanelMissing: return "panel_unconfirmed";
    case Notice::Unavailable: return "unavailable";
    default: return "none";
    }
}
} // namespace together::mhw
