#pragma once

#include "version.hpp"
#include <safetyhook.hpp>

namespace together::mhw {
inline bool prepareShared(SafetyHookMid& output, safetyhook::MidHookFn callback) {
    if (inspectMain() != MainPath::Shared) return false;
    auto hook = SafetyHookMid::create(reinterpret_cast<void*>(base + mainBody), callback,
                                     SafetyHookMid::StartDisabled);
    // Move only the seven-byte load. Leave the virtual call untouched.
    if (!hook || hook->original_bytes().size() != 7 ||
        std::memcmp(hook->original_bytes().data(), mainBodyPattern.data(), 7)) return false;
    output = std::move(*hook);
    return true;
}
} // namespace together::mhw
