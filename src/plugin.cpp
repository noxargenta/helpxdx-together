#include "game.hpp"
#include "frame_hook.hpp"

#include <safetyhook.hpp>
#include <array>
#include <memory>
#include <intrin.h>
#include <atomic>
#include <cstdio>
#include <cwchar>
#include <string_view>

namespace together::mhw {
namespace {
HMODULE self{};
std::atomic_bool ready{};
std::atomic_bool scheduled{};
MainUpdate originalMain{};
ChatSend originalChat{};
JoinResult originalJoin{};
RecordForUi originalRecord{};
MainUpdate originalKeyboard{};
SRWLOCK logLock = SRWLOCK_INIT;

int onFault(DWORD code) noexcept {
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_IN_PAGE_ERROR &&
        code != EXCEPTION_ILLEGAL_INSTRUCTION) return EXCEPTION_CONTINUE_SEARCH;
    return EXCEPTION_EXECUTE_HANDLER;
}

void updateIfReady() {
    if (running()) {
        __try { update(); }
        __except (onFault(GetExceptionCode())) { fault(GetExceptionCode()); }
    }
}

void sharedUpdate(SafetyHookContext&) { updateIfReady(); }

void mainUpdate(Address main) {
    updateIfReady();
    originalMain(main);
}

void send(Address obj, const char* value, int target) {
    if (running() && value && obj == singleton(chat) &&
        reinterpret_cast<Address>(_ReturnAddress()) == base + chatReturn) {
        __try {
            const auto n = strnlen(value, 80);
            const auto cmd = parseCommand({value, n});
            if (cmd != Command::Other) {
                command(cmd);
                return;
            }
        } __except (onFault(GetExceptionCode())) {
            fault(GetExceptionCode());
            return;
        }
    }
    originalChat(obj, value, target);
}

bool join(Address net, unsigned slot, unsigned index) {
    // Only the rescue branch of uGUIQuestSelect, never the hall search or an invite.
    if (running() && !slot && reinterpret_cast<Address>(_ReturnAddress()) == base + sosReturn) {
        __try { observeSelection(net, index); }
        __except (onFault(GetExceptionCode())) { fault(GetExceptionCode()); }
    }
    return originalJoin(net, slot, index);
}

Address record(Address ui, int index) {
    // Only the local, short-lived validator context resolves to a Steam record.
    if (running()) {
        if (auto p = validationRecord(ui, index)) return p;
    }
    return originalRecord(ui, index);
}

void scanKeyboard(Address keyboard) {
    originalKeyboard(keyboard);
    if (running() && reinterpret_cast<Address>(_ReturnAddress()) == base + keyboardReturn) {
        __try { keyboardUpdated(keyboard); }
        __except (onFault(GetExceptionCode())) { fault(GetExceptionCode()); }
    }
}

struct Hooks {
    std::array<SafetyHookInline, 5> slots;
    SafetyHookMid shared;
};

template<class Fn>
bool prepare(SafetyHookInline& slot, Address rva, Fn hook, Fn& trampoline) {
    auto result = SafetyHookInline::create(reinterpret_cast<Fn>(base + rva), hook,
                                           SafetyHookInline::StartDisabled);
    if (!result) {
        log("hook unavailable at RVA", static_cast<std::uint32_t>(rva));
        log("SafetyHook error code plus one", 1u + result.error().type);
        return false;
    }
    slot = std::move(*result);
    trampoline = slot.original<Fn>();
    return trampoline != nullptr;
}

bool activate(const Startup& config) {
    auto hooks = std::make_unique<Hooks>();
    auto& slots = hooks->slots;
    if (!prepare(slots[0], sendText, &send, originalChat) ||
        !prepare(slots[1], joinResult, &join, originalJoin) ||
        !prepare(slots[2], getRecord, &record, originalRecord)) return false;
    auto& shared = hooks->shared;
    if (config.main == MainPath::Original) {
        if (!prepare(slots[4], mainTick, &mainUpdate, originalMain)) return false;
    } else if (config.main == MainPath::Shared) {
        if (!prepareShared(shared, sharedUpdate)) {
            log("main update - shared hook unavailable at RVA", mainBody);
            return false;
        }
    } else return false;
    features = config.available;
    if (features.keyboard && !prepare(slots[3], keyboardScan, &scanKeyboard, originalKeyboard)) {
        slots[3].reset();
        features.keyboard = false;
    }
    if (inspectStartup(self) != config) {
        log("startup - interfaces changed during initialization");
        return false;
    }

    // The DLL is pinned. Keep the trampolines alive through process teardown,
    // including if another thread is already in a pass-through hook on failure.
    (void)hooks.release();
    for (auto& slot : slots) {
        if (!slot) continue;
        if (auto status = slot.enable(); !status) {
            log("activation failed at RVA", static_cast<std::uint32_t>(slot.target_address() - base));
            log("SafetyHook error code plus one", 1u + status.error().type);
            if (&slot == &slots[3]) {
                features.keyboard = false;
                continue;
            }
            for (auto& previous : slots) if (previous.enabled()) (void)previous.disable();
            return false;
        }
    }
    if (shared) {
        if (inspectMain() != MainPath::Shared || !shared.enable()) {
            log("activation failed at shared main RVA", mainBody);
            for (auto& slot : slots) if (slot.enabled()) (void)slot.disable();
            return false;
        }
        log("main update - shared entry compatibility active");
    }
    if (!features.keyboard) log("optional - close menus manually");
    if (!features.names) log("optional - generic quest messages");
    if (!features.investigations) log("optional - investigations unavailable");
    if (!features.special) log("optional - special quests unavailable");
    if (!features.expeditions) log("optional - expedition details unavailable");
    return true;
}

DWORD WINAPI initialize(void*) {
    base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    if (!compatibleBuild()) {
        log("disabled - unsupported executable");
        return 0;
    }
    HMODULE pinned{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                            reinterpret_cast<LPCWSTR>(self), &pinned)) return 0;
    log("helpxdx-together " TOGETHER_VERSION " - checking 15.23.00");
    const auto initTime = tickMs();
    // Do not patch while a loader is still updating the interfaces. All retries
    // happen before any hook is enabled, on the initialization thread only.
    StartupSamples samples;
    bool stable = false;
    Sleep(2000);
    for (unsigned i = 0; i <= 32; ++i) {
        if (i) Sleep(250);
        if (samples.observe(inspectStartup(self))) {
            stable = true;
            break;
        }
        if (i == 2) log("startup - waiting for stable interfaces");
    }
    const auto& config = samples.previous;
    switch (config.category) {
    case CategoryStatus::QuestLoader: log("quest category - QuestLoader compatibility active"); break;
    case CategoryStatus::UnknownOwner: log("quest category - unrecognized redirect owner"); break;
    case CategoryStatus::InvalidCaller: log("quest category - caller mismatch"); break;
    case CategoryStatus::UnknownEntry: log("quest category - unrecognized entry"); break;
    default: break;
    }
    switch (config.main) {
    case MainPath::UnknownEntry: log("main update - unrecognized entry"); break;
    case MainPath::InvalidTarget: log("main update - unexpected redirect target"); break;
    case MainPath::ChangedBody: log("main update - shared location changed", mainBody); break;
    default: break;
    }
    if (config.blocked) {
        log("disabled - expected code not present at RVA", static_cast<std::uint32_t>(config.blocked));
        return 0;
    }
    if (!stable) {
        log("disabled - interfaces did not stabilize");
        return 0;
    }
    try {
        if (!activate(config)) {
            log("disabled - activating hooks failed");
            return 0;
        }
        char summary[256]{};
        std::snprintf(summary, sizeof(summary),
            "startup - elapsed_ms=%llu frame=%s category=%s keyboard=%d names=%d investigations=%d special=%d expeditions=%d enabled=1",
            static_cast<unsigned long long>(tickMs() - initTime),
            config.main == MainPath::Shared ? "shared" : "original",
            config.category == CategoryStatus::QuestLoader ? "QuestLoader" : "original",
            features.keyboard, features.names, features.investigations, features.special, features.expeditions);
        log(summary);
        ready.store(true);
        log("ready - local commands and SOS tracking installed");
    } catch (...) {
        log("disabled - hook initialization exception");
    }
    return 0;
}

bool schedule() noexcept {
    if (scheduled.exchange(true)) return true;
    HANDLE thread = CreateThread(nullptr, 0, &initialize, nullptr, 0, nullptr);
    if (!thread) {
        scheduled.store(false);
        return false;
    }
    CloseHandle(thread);
    return true;
}
}

bool running() noexcept { return ready.load(); }

void log(const char* event, std::uint32_t code) noexcept {
    wchar_t path[MAX_PATH]{};
    const auto count = GetModuleFileNameW(self, path, MAX_PATH);
    if (!count || count >= MAX_PATH) return;
    auto dot = std::wcsrchr(path, L'.');
    if (!dot || dot - path + 5 > MAX_PATH) return;
    wcscpy_s(dot, 5, L".log");
    AcquireSRWLockExclusive(&logLock);
    FILE* file{};
    if (!_wfopen_s(&file, path, L"ab") && file) {
        SYSTEMTIME t{};
        GetLocalTime(&t);
        std::fprintf(file, "%04u-%02u-%02u %02u:%02u:%02u.%03u %s", t.wYear, t.wMonth, t.wDay,
                     t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, event);
        if (code) std::fprintf(file, " (0x%08X)", code);
        std::fputs("\r\n", file);
        std::fclose(file);
    }
    ReleaseSRWLockExclusive(&logLock);
}

void fault(std::uint32_t code) noexcept {
    if (ready.exchange(false)) log("disabled - unexpected game state", code);
}

} // namespace together::mhw

extern "C" __declspec(dllexport) bool Load() {
    return together::mhw::schedule();
}

BOOL WINAPI DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        together::mhw::self = module;
        DisableThreadLibraryCalls(module);
        together::mhw::schedule();
    }
    return TRUE;
}
