#pragma once

#include "version.hpp"
#include <safetyhook.hpp>

namespace together::mhw {
inline bool prepareShared(SafetyHookMid& output, safetyhook::MidHookFn callback) {
    auto hook = SafetyHookMid::create(reinterpret_cast<void*>(base + mainBody), callback,
                                     SafetyHookMid::StartDisabled);
    if (!hook) return false;
    output = std::move(*hook);
    return true;
}
} // namespace together::mhw
