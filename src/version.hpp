#pragma once
#include <Windows.h>
#include <cstdint>
#include <cstring>

namespace together::mhw {
using Address = std::uintptr_t;
inline Address base{};
inline constexpr std::uint32_t imageSize = 0x055D3000;

// Steam 582010, build 15539686, game revision 421810. All offsets are image-relative.
inline constexpr Address steamUserContext = 0x3E862D0;
inline constexpr Address steamUtilsContext = 0x3E86DB0;
inline constexpr Address steamMatchmakingContext = 0x3E9A6D8;
inline constexpr Address area = 0x51C42B8;
inline constexpr Address network = 0x51C46B8;
inline constexpr Address gui = 0x51C4640;
inline constexpr Address player = 0x50139A0;
inline constexpr Address quest = 0x500ED30;
inline constexpr Address chat = 0x500CE70;
inline constexpr Address sosReturn = 0x1141B5F;
inline constexpr Address keyboardReturn = 0x485DA7;
inline constexpr Address mainTick = 0x1AF2B60;
inline constexpr Address mainBody = mainTick + 25;
inline constexpr Address sendText = 0x1A53100;
inline constexpr Address localMessage = 0x1A540D0;
inline constexpr Address questName = 0x1B57BE0;
inline constexpr Address online = 0x1B02720;
inline constexpr Address joinResult = 0x1B03280;
inline constexpr Address joinRoom = 0x1B03870;
inline constexpr Address getRecord = 0x114ACD0;
inline constexpr Address getDefinition = 0x114AB90;
inline constexpr Address questCategory = 0x19751B0;
inline constexpr Address canJoin = 0x11453B0;
inline constexpr Address initRecord = 0x1313560;
inline constexpr Address unpackRecord = 0x1315650;
inline constexpr Address accept = 0x1B659B0;
inline constexpr Address markRescue = 0x1B0F070;
inline constexpr Address afterRequest = 0x1B6BB00;
inline constexpr Address approval = 0x1B55310;
inline constexpr Address abortRequest = 0x1B661E0;
inline constexpr Address isLeader = 0x1B02960;
inline constexpr Address onJoined = 0x1AFB9B0;
inline constexpr Address removeCallback = 0x1B0CE70;
inline constexpr Address localOwnsQuest = 0x1B02080;
inline constexpr Address questSelectTable = 0x3225808;
inline constexpr Address finishSelection = 0x114E460;

inline constexpr Address questRank = 0xF2B940;
inline constexpr Address investigationInit = 0x1140790;
inline constexpr Address investigationFill = 0x114A860;
inline constexpr Address investigationId = 0x1975C00;
inline constexpr Address investigationAccept = 0x1B5A150;
inline constexpr Address specialAccept = 0x1B51210;
inline constexpr Address questMap = 0x1975490;
inline constexpr Address expeditionFill = 0x114A6C0;
inline constexpr Address expeditionAssign = 0x1141260;

inline constexpr Address keyboardScan = 0x22E74F0;

inline constexpr Address departEntry = 0x1B69F10;
inline constexpr Address cancelEntry = 0x1B66370;

template<class T>
T at(Address object, Address offset = 0) noexcept {
    T result{};
    std::memcpy(&result, reinterpret_cast<const void*>(object + offset), sizeof(T));
    return result;
}

template<class T>
void set(Address object, Address offset, T value) noexcept {
    std::memcpy(reinterpret_cast<void*>(object + offset), &value, sizeof(T));
}

#ifdef TOGETHER_SIMULATION
Address simulatedFunction(Address offset) noexcept;
std::uint64_t tickMs() noexcept;
template<class Func>
Func fn(Address offset) noexcept { return reinterpret_cast<Func>(simulatedFunction(offset)); }
#else
inline std::uint64_t tickMs() noexcept { return GetTickCount64(); }
template<class Func>
Func fn(Address offset) noexcept { return reinterpret_cast<Func>(base + offset); }
#endif

inline Address singleton(Address offset) noexcept { return at<Address>(base, offset); }

} // namespace together::mhw
