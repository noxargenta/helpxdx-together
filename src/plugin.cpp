#include "game.hpp"
#include "frame_hook.hpp"
#include "log_file.hpp"

#include <safetyhook.hpp>
#include <array>
#include <intrin.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <new>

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

// Publish once, after all original callbacks have been saved. A fault in a
// callback affects only that invocation. Throttle its log, never the hooks.
bool running() noexcept { return ready.load(); }

template<Address site>
void reportFault(const char* message, DWORD code) noexcept {
    static std::atomic<Ms> nextLog{};
    auto next = nextLog.load();
    const auto now = tickMs();
    if (now >= next && nextLog.compare_exchange_strong(next, now + 5000))
        log(message, code);
}

void updateIfReady() {
    if (running()) {
        __try { update(); }
        __except (onFault(GetExceptionCode())) { reportFault<mainTick>("frame fault", GetExceptionCode()); }
    }
}

void sharedUpdate(SafetyHookContext&) { updateIfReady(); }

void mainUpdate(Address main) {
    updateIfReady();
    originalMain(main);
}

void send(Address obj, const char* value, int target) {
    // A peer may forward a local send from a different call site.
    if (running() && obj && value) {
        __try {
            if (handleChat(obj, value)) return;
        } __except (onFault(GetExceptionCode())) {
            reportFault<sendText>("command fault", GetExceptionCode());
            return;
        }
    }
    originalChat(obj, value, target);
}

bool join(Address net, unsigned slot, unsigned index) {
    // Only the rescue branch of uGUIQuestSelect, never the hall search or an invite.
    if (running() && !slot && reinterpret_cast<Address>(_ReturnAddress()) == base + sosReturn) {
        __try { observeSelection(net, index); }
        __except (onFault(GetExceptionCode())) { reportFault<joinResult>("selection fault", GetExceptionCode()); }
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
        __except (onFault(GetExceptionCode())) { reportFault<keyboardScan>("keyboard fault", GetExceptionCode()); }
    }
}

struct Hooks {
    std::array<SafetyHookInline, 5> slots;
    SafetyHookMid shared;
    SafetyHookMid depart;
    SafetyHookMid cancel;
};

void observeDeparture(SafetyHookContext& ctx) {
    if (!running() || !ctx.rcx) return;
    __try { if (ctx.rcx == singleton(quest)) ++departureEvents; }
    __except (onFault(GetExceptionCode())) {
        ++departureEvents; // Never infer that a departure was absent on a failed read.
        reportFault<departEntry>("departure observer fault", GetExceptionCode());
    }
}

void observeCancellation(SafetyHookContext& ctx) {
    if (!running() || !ctx.rcx) return;
    __try { if (ctx.rcx == singleton(quest)) ++cancelEvents; }
    __except (onFault(GetExceptionCode())) {
        ++cancelEvents;
        reportFault<cancelEntry>("cancel observer fault", GetExceptionCode());
    }
}

bool observe(SafetyHookMid& slot, Address site, safetyhook::MidHookFn callback) {
    auto hook = SafetyHookMid::create(reinterpret_cast<void*>(base + site), callback,
                                     SafetyHookMid::StartDisabled);
    if (!hook) return false;
    slot = std::move(*hook);
    return slot.enable() && slot.enabled();
}

template<class Fn>
bool install(SafetyHookInline& slot, Address site, Fn callback, Fn& original) {
    auto hook = SafetyHookInline::create(reinterpret_cast<Fn>(base + site), callback,
                                        SafetyHookInline::StartDisabled);
    if (!hook) {
        if (site == sendText) log("chat command callback unavailable reason=create_failed");
        log("SafetyHook error code plus one", 1u + hook.error().type);
        return false;
    }
    slot = std::move(*hook);
    original = slot.original<Fn>();
    if (original && slot.enable() && slot.enabled()) return true;
    if (site == sendText)
        log(original ? "chat command callback unavailable reason=enable_failed" :
                       "chat command callback unavailable reason=original_missing");
    return false;
}

bool installAt(Hooks& h, Address site) noexcept {
    // SafetyHook reads code and writes a detour. Never give it data or an
    // unmapped page. No version, entry bytes or redirect owner are inspected.
    MEMORY_BASIC_INFORMATION page{};
    if (!base || !VirtualQuery(reinterpret_cast<const void*>(base + site), &page, sizeof(page)) ||
        reinterpret_cast<Address>(page.AllocationBase) != base || page.State != MEM_COMMIT ||
        (page.Protect & PAGE_GUARD) ||
        !(page.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) {
        if (site == sendText) log("chat command callback unavailable reason=entry_unavailable");
        return false;
    }
    try {
        switch (site) {
        case mainBody: return prepareShared(h.shared, sharedUpdate) && h.shared.enable() && h.shared.enabled();
        case mainTick: return install(h.slots[4], site, &mainUpdate, originalMain);
        case sendText: return install(h.slots[0], site, &send, originalChat);
        case joinResult: return install(h.slots[1], site, &join, originalJoin);
        case getRecord: return install(h.slots[2], site, &record, originalRecord);
        case keyboardScan: return install(h.slots[3], site, &scanKeyboard, originalKeyboard);
        case departEntry: return observe(h.depart, site, &observeDeparture);
        case cancelEntry: return observe(h.cancel, site, &observeCancellation);
        }
    } catch (...) {
        if (site == sendText) log("chat command callback unavailable reason=install_exception");
        log("hook installation exception", static_cast<std::uint32_t>(site));
    }
    return false;
}

DWORD WINAPI initialize(void*) {
    log("helpxdx-together " TOGETHER_VERSION " - loaded");
    base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    HMODULE pinned{};
    constexpr DWORD fromAddress = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | fromAddress, reinterpret_cast<LPCWSTR>(self), &pinned)
        && !GetModuleHandleExW(fromAddress, reinterpret_cast<LPCWSTR>(self), &pinned))
        log("module reference unavailable", GetLastError());

    Sleep(2000); // Let Stracker finish loading the other plugins.
    // Process-lifetime hooks. Avoid running detour destructors in DLL teardown.
    alignas(Hooks) static unsigned char storage[sizeof(Hooks)];
    auto& hooks = *new (storage) Hooks{};
    attachHooks([&](Address site) noexcept {
        const bool ok = installAt(hooks, site);
        if (!ok) log("hook unavailable at RVA", static_cast<std::uint32_t>(site));
        return ok;
    });
    if (!features.commands) log("chat hook unavailable - do not send commands");
    if (!features.keyboard) log("close menus manually");
    if (!recoveryObservers) log("standby window rebind unavailable - incomplete selection, departure or cancel observation");
    logCapabilities();
    ready.store(true);
    if (!features.frames)
        log(features.commands ? "loaded - diagnostic command only, frame hook unavailable" :
            "loaded - log only, frame and command hooks unavailable");
    else if (features.host && features.follow && features.commands && features.keyboard && recoveryObservers)
        log("ready - local commands and SOS tracking installed");
    else log("ready - limited functionality, see capabilities");
    return 0;
}

void schedule() noexcept {
    if (scheduled.exchange(true)) return;
    HANDLE thread = CreateThread(nullptr, 0, &initialize, nullptr, 0, nullptr);
    if (thread) CloseHandle(thread);
    else if (!QueueUserWorkItem(&initialize, nullptr, WT_EXECUTEDEFAULT)) {
        scheduled.store(false); // Allow the loader's next Load() to retry.
        log("initialization worker unavailable", GetLastError());
    }
}
}

void log(const char* event, std::uint32_t code) noexcept {
    wchar_t path[MAX_PATH]{};
    const auto count = GetModuleFileNameW(self, path, MAX_PATH);
    if (!count || count >= MAX_PATH) return;
    auto dot = std::wcsrchr(path, L'.');
    if (!dot || dot - path + 5 > MAX_PATH) return;
    wcscpy_s(dot, 5, L".log");
    AcquireSRWLockExclusive(&logLock);
    logfile::append(path, event, code);
    ReleaseSRWLockExclusive(&logLock);
}

} // namespace together::mhw

extern "C" __declspec(dllexport) bool Load() {
    together::mhw::schedule();
    return true;
}

BOOL WINAPI DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        together::mhw::self = module;
        DisableThreadLibraryCalls(module);
        together::mhw::schedule();
    }
    return TRUE;
}
