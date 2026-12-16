#pragma once
#include "version.hpp"

namespace together::mhw {
// Actual installation results. No executable fingerprints or plugin allowlist.
// The game adapter fixture supplies the same interfaces without installing hooks.
struct Features {
    bool frames{true};
    bool commands{true};
    bool host{true};
    bool follow{true};
    bool keyboard{true};
};
inline Features features;
inline bool recoveryObservers{};

template<class Install>
void attachHooks(Install install) noexcept {
    // The shared site also runs when a peer wraps the function entry.
    // Install at most one frame callback. Try every independent site.
    const bool frames = install(mainBody) || install(mainTick);
    const bool commands = install(sendText);
    const bool selection = install(joinResult);
    const bool record = install(getRecord);
    const bool keyboardHook = install(keyboardScan);
    const bool depart = install(departEntry);
    const bool cancel = install(cancelEntry);
    features = {frames, commands, frames && selection, frames && record, keyboardHook};
    // Window rebinding requires observation of selections, departures and cancellations.
    recoveryObservers = features.follow && selection && depart && cancel;
}

inline int onFault(DWORD code) noexcept {
    return code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_IN_PAGE_ERROR ||
        code == EXCEPTION_ILLEGAL_INSTRUCTION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
}
} // namespace together::mhw
