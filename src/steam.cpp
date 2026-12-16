#include "steam.hpp"
#include "hooks.hpp"

#include <Windows.h>
#include <cstring>
#include <atomic>

namespace together {
namespace {
// Steamworks LobbyDataUpdate_t, Windows x64. The loader pins this DLL for
// the game lifetime, so the callback object remains valid until Steam shuts down.
struct LobbyUpdate {
    Id room, member;
    std::uint8_t success;
};
static_assert(sizeof(LobbyUpdate) == 24);

class LobbyObserver final {
public:
    static constexpr int eventId = 505;
    virtual void Run(void* p) {
        if (!p) return;
        const auto& update = *static_cast<const LobbyUpdate*>(p);
        if (update.room == update.member && update.room == wanted.load())
            result.store(update.success ? update.room : ~update.room);
    }
    virtual void Run(void* p, bool ioFailure, std::uint64_t) {
        if (!ioFailure) Run(p);
    }
    virtual int GetCallbackSizeBytes() { return sizeof(LobbyUpdate); }

    // ABI fields of CCallbackBase. No virtual destructor.
    std::uint8_t flags{};
    int callbackId{eventId};
    std::atomic<Id> wanted{}, result{};
};
static_assert(sizeof(LobbyObserver) == 32);
LobbyObserver observer;
bool registered{};

template<typename T>
bool bind(HMODULE lib, T& out, const char* name) noexcept {
    FARPROC fn = GetProcAddress(lib, name);
    static_assert(sizeof(out) == sizeof(fn));
    std::memcpy(&out, &fn, sizeof(fn));
    return fn != nullptr;
}

// An interface context may be temporarily unavailable. Fall back to that
// interface's public getter without rejecting other working contexts.
void* getContext(void** (*context)(void*), mhw::Address offset) noexcept {
    __try {
        const auto descriptor = mhw::base + offset;
        if (!mhw::at<mhw::Address>(descriptor)) return nullptr;
        auto pp = context(reinterpret_cast<void*>(descriptor));
        return pp ? *pp : nullptr;
    } __except (mhw::onFault(GetExceptionCode())) {
        return nullptr;
    }
}

std::string_view bounded(const char* text, std::size_t max) noexcept {
    if (!text) return {};
    const auto n = strnlen(text, max);
    return n < max ? std::string_view(text, n) : std::string_view{};
}
}

bool Steam::connect() noexcept {
#ifdef TOGETHER_SIMULATION
    auto lib = GetModuleHandleW(nullptr);
#else
    auto lib = GetModuleHandleW(L"steam_api64.dll");
#endif
    mm_ = utils_ = user_ = nullptr;
    state_ = State::MissingLibrary;
    if (!lib) return false;
    state_ = State::MissingExports;
    void (*subscribe)(void*, int){};
    void** (*context)(void*){};
    int (*currentUser)(){};
    using Interface = void* (*)();
    Interface getUser{}, getUtils{}, getMatchmaking{};
    if (!bind(lib, subscribe, "SteamAPI_RegisterCallback") ||
        !bind(lib, currentUser, "SteamAPI_GetHSteamUser") ||
        !bind(lib, userId_, "SteamAPI_ISteamUser_GetSteamID") ||
        !bind(lib, owner_, "SteamAPI_ISteamMatchmaking_GetLobbyOwner") ||
        !bind(lib, count_, "SteamAPI_ISteamMatchmaking_GetNumLobbyMembers") ||
        !bind(lib, getMember_, "SteamAPI_ISteamMatchmaking_GetLobbyMemberData") ||
        !bind(lib, setMember_, "SteamAPI_ISteamMatchmaking_SetLobbyMemberData") ||
        !bind(lib, request_, "SteamAPI_ISteamMatchmaking_RequestLobbyData") ||
        !bind(lib, data_, "SteamAPI_ISteamMatchmaking_GetLobbyData")) return false;
    state_ = State::NoUser;
    if (!currentUser()) return false;
    // The clock only seeds the host's HX1 serial for older clients.
    bind(lib, time_, "SteamAPI_ISteamUtils_GetServerRealTime");

    // Use the game's Steamworks interface contexts with the same SDK version
    // selected by the game. Some distributions only expose versioned getters.
    state_ = State::NoInterfaces;
    if (bind(lib, context, "SteamInternal_ContextInit") && mhw::base) {
        user_ = getContext(context, mhw::steamUserContext);
        if (time_) utils_ = getContext(context, mhw::steamUtilsContext);
        mm_ = getContext(context, mhw::steamMatchmakingContext);
    }
    if (!user_ && (bind(lib, getUser, "SteamAPI_SteamUser_v021") ||
                   bind(lib, getUser, "SteamAPI_SteamUser_v020"))) user_ = getUser();
    if (time_ && !utils_ && (bind(lib, getUtils, "SteamAPI_SteamUtils_v010") ||
                    bind(lib, getUtils, "SteamAPI_SteamUtils_v009"))) utils_ = getUtils();
    if (!mm_ && bind(lib, getMatchmaking, "SteamAPI_SteamMatchmaking_v009"))
        mm_ = getMatchmaking();
    if (!mm_ || !user_) return false;
    state_ = State::NoIdentity;
    if (!userId_(user_)) return false;
    if (!registered) {
        subscribe(&observer, LobbyObserver::eventId);
        registered = true;
    }
    state_ = State::Ready;
    return true;
}

Party Steam::party(Id hall) const noexcept {
    if (!hall || !mm_ || !user_ || count_(mm_, hall) <= 0) return {};
    Party p{hall, owner_(mm_, hall), userId_(user_)};
    return p.valid() ? p : Party{};
}

Seconds Steam::now() const noexcept {
    if (!utils_ || !time_) return 0;
    __try { return time_(utils_); }
    __except (mhw::onFault(GetExceptionCode())) { return 0; }
}

std::optional<Offer> Steam::read(const Party& p) const noexcept {
    lastRead_ = ReadResult::Empty;
    if (!mm_ || !p.valid() || p.isHost()) return {};
    __try {
        const auto raw = getMember_(mm_, p.hall, p.owner, channel);
        if (!raw || !raw[0]) return {};
        const auto text = bounded(raw, Wire{}.size());
        const auto value = decode(text);
        // Report another protocol only for a well-formed, versioned HX envelope.
        if (value) lastRead_ = ReadResult::Ok;
        else if (text.size() == Wire{}.size() - 1 && text.starts_with("HX") &&
                 text[2] >= '0' && text[2] <= '9' && text[2] != '1' &&
                 text.find_first_not_of("0123456789abcdefABCDEF", 3) == text.npos)
            lastRead_ = ReadResult::Incompatible;
        else lastRead_ = ReadResult::Malformed;
        return value;
    } __except (mhw::onFault(GetExceptionCode())) {
        lastRead_ = ReadResult::Fault;
        return {};
    }
}

bool Steam::write(const Party& p, const Wire& message) const noexcept {
    __try {
        if (!mm_ || !p.valid() || (message[0] && !p.isHost()) || party(p.hall) != p) return false;
        setMember_(mm_, p.hall, channel, message.data());
        return true;
    } __except (mhw::onFault(GetExceptionCode())) { return false; }
}

void Steam::clearQuery() const noexcept {
    observer.wanted.store(0);
    observer.result.store(0);
}

bool Steam::request(Id room) const noexcept {
    clearQuery();
    if (!mm_ || !room) return false;
    observer.wanted.store(room);
    __try {
        if (request_(mm_, room)) return true;
    } __except (mhw::onFault(GetExceptionCode())) {}
    observer.wanted.store(0);
    return false;
}

bool Steam::fresh(Id room) const noexcept {
    return room && observer.wanted.load() == room && observer.result.load() == room;
}

bool Steam::roomFailed(Id room) const noexcept {
    // Steam lobby IDs have a fixed high byte. The complement cannot be a valid lobby.
    return room && observer.wanted.load() == room && observer.result.load() == ~room;
}

std::string_view Steam::field(Id room, const char* key) const noexcept {
    if (!mm_ || !room) return {};
    __try { return bounded(data_(mm_, room, key), 512); }
    __except (mhw::onFault(GetExceptionCode())) { return {}; }
}
} // namespace together
