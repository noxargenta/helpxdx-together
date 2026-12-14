#include "version.hpp"

#include <cwchar>

namespace together::mhw {
namespace {
bool executable(Address p, std::size_t length, MEMORY_BASIC_INFORMATION& info) noexcept {
    if (!p || VirtualQuery(reinterpret_cast<const void*>(p), &info, sizeof(info)) != sizeof(info) ||
        info.State != MEM_COMMIT || (info.Protect & PAGE_GUARD) ||
        !(info.Protect & (PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)))
        return false;
    const auto offset = p - reinterpret_cast<Address>(info.BaseAddress);
    return offset < info.RegionSize && length <= info.RegionSize - offset;
}

bool sameDirectoryQuestLoader(Address p, HMODULE self) noexcept {
    MEMORY_BASIC_INFORMATION info{};
    if (!self || !executable(p, 1, info) || info.Type != MEM_IMAGE) return false;
    wchar_t peer[MAX_PATH]{}, own[MAX_PATH]{};
    const auto n = GetModuleFileNameW(static_cast<HMODULE>(info.AllocationBase), peer, MAX_PATH);
    const auto m = GetModuleFileNameW(self, own, MAX_PATH);
    if (!n || !m || n >= MAX_PATH || m >= MAX_PATH) return false;
    const auto leaf = std::wcsrchr(peer, L'\\');
    const auto ours = std::wcsrchr(own, L'\\');
    if (!leaf || !ours || leaf - peer != ours - own) return false;
    return _wcsicmp(leaf + 1, L"QuestLoader.dll") == 0 &&
           _wcsnicmp(peer, own, static_cast<std::size_t>(leaf - peer + 1)) == 0;
}

// QuestLoader's MinHook x64 relay. Inspect one hop only. Never alter the relay
// or call its destination directly. The normal game entry remains in use.
Address readRelay(Address p) noexcept {
    MEMORY_BASIC_INFORMATION info{};
    if (!executable(p, 14, info) || info.Type != MEM_PRIVATE) return 0;
    __try {
        if (at<std::uint16_t>(p) != 0x25FF || at<std::uint32_t>(p, 2) != 0) return 0;
        return at<Address>(p, 6);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
}

const CategoryProbe localCategoryProbe{&sameDirectoryQuestLoader, &readRelay};

MainPath inspectMain() noexcept {
    const auto entry = base + mainTick;
    const auto bytes = reinterpret_cast<const char*>(entry);
    if (!std::memcmp(bytes, mainPrologue.data(), mainPrologue.size())) return MainPath::Original;
    Address target{};
    if (at<BYTE>(entry) == 0xE9) {
        // MinHook preserves the tail. SafetyHook pads the two relocated instructions.
        const bool tail = !std::memcmp(bytes + 5, mainPrologue.data() + 5, mainPrologue.size() - 5);
        const bool padded = at<unsigned>(entry, 5) == 0x90909090u &&
            !std::memcmp(bytes + 9, mainPrologue.data() + 9, mainPrologue.size() - 9);
        if (!tail && !padded) return MainPath::UnknownEntry;
        target = entry + 5 + at<std::int32_t>(entry, 1);
    } else if (at<std::uint16_t>(entry) == 0x25FF && at<unsigned>(entry, 2) == 0) {
        target = at<Address>(entry, 6);
    } else return MainPath::UnknownEntry;

    // Do not call or modify the other plugin's destination.
    MEMORY_BASIC_INFORMATION info{};
    if (!executable(target, 1, info) || reinterpret_cast<Address>(info.AllocationBase) == base ||
        (info.Type != MEM_PRIVATE && info.Type != MEM_IMAGE)) return MainPath::InvalidTarget;
    if (std::memcmp(reinterpret_cast<const void*>(base + mainBody),
                    mainBodyPattern.data(), mainBodyPattern.size())) return MainPath::ChangedBody;
    return MainPath::Shared;
}

Startup inspectStartup(HMODULE self, const CategoryProbe& probe) noexcept {
    Startup state;
    state.main = inspectMain();
    state.category = inspectCategory(self, probe);
    state.blocked = mismatch(state.category, &state.available);
    if (state.main != MainPath::Original && state.main != MainPath::Shared) state.blocked = mainTick;
    return state;
}

CategoryStatus inspectCategory(HMODULE self, const CategoryProbe& probe) noexcept {
    constexpr Address categoryCall = 0x11453DE; // uGUIQuestSelect eligibility check
    const auto entry = base + questCategory;
    for (const auto& sig : signatures) {
        if (sig.offset != questCategory) continue;
        const auto bytes = reinterpret_cast<const char*>(entry);
        if (!std::memcmp(bytes, sig.bytes.data(), sig.bytes.size())) return CategoryStatus::Original;
        if (at<BYTE>(entry) != 0xE9 || sig.bytes.size() < 12 ||
            std::memcmp(bytes + 5, sig.bytes.data() + 5, sig.bytes.size() - 5))
            return CategoryStatus::UnknownEntry;
        if (at<BYTE>(base, categoryCall) != 0xE8 ||
            categoryCall + 5 + at<std::int32_t>(base, categoryCall + 1) != questCategory)
            return CategoryStatus::InvalidCaller;
        const auto first = entry + 5 + at<std::int32_t>(entry, 1);
        if (probe.isPeer(first, self)) return CategoryStatus::QuestLoader;
        const auto next = probe.relayTarget(first);
        return next && probe.isPeer(next, self) ? CategoryStatus::QuestLoader : CategoryStatus::UnknownOwner;
    }
    return CategoryStatus::UnknownEntry;
}
} // namespace together::mhw
