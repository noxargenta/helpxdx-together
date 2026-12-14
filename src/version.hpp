#pragma once
#include <Windows.h>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace together::mhw {
using Address = std::uintptr_t;
inline Address base{};
inline constexpr std::uint32_t timeStamp = 0x66D13CB6;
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
inline constexpr Address chatReturn = 0x1D7E1DC;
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
inline constexpr Address finishReturn = 0x114E3EC;
inline constexpr Address prepareReturn = 0x114E5CD;
inline constexpr Address finishPanel = 0x114FA30;
inline constexpr Address panelReturn = 0x114E573;
inline constexpr Address panelDispatch = 0x1140050;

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

struct Signature {
    Address offset;
    std::string_view bytes;
};

using namespace std::literals::string_view_literals;
inline constexpr auto mainPrologue = "\x40\x53\x48\x81\xec\x80\x00\x00\x00\x48\x8b\xd9"sv;
// SharpPluginLoader locates Main:Update 25 bytes before this instruction.
inline constexpr auto mainBodyPattern = "\x48\x8b\x8b\x88\xf8\x0a\x00\x48\x8b\x01\xff\x50\x48"sv;
inline constexpr Signature signatures[] = {
    {keyboardScan, "\x48\x89\x5c\x24\x08\x48\x89\x6c\x24\x10\x48\x89"sv},
    {questRank, "\x48\x89\x5c\x24\x08\x57\x48\x83\xec\x50\x8b\xd9"sv},
    {investigationInit, "\x48\x89\x7c\x24\x08\x45\x33\xc0\x48\x8d\x79\x2c"sv},
    {investigationFill, "\x48\x89\x5c\x24\x08\x57\x48\x83\xec\x20\x8b\x81"sv},
    {investigationId, "\xb8\x1f\x85\xeb\x51\xf7\xe9\xc1\xfa\x05\x8b\xc2"sv},
    {investigationAccept, "\x48\x89\x5c\x24\x18\x48\x89\x6c\x24\x20\x56\x57"sv},
    {specialAccept, "\x40\x53\x48\x83\xec\x20\x44\x8b\xc2\x48\x8b\xd9"sv},
    {questMap, "\x33\xd2\x81\xf9\xf9\xc0\x00\x00\x0f\x87\x9d\x00"sv},
    {expeditionFill, "\x48\x89\x5c\x24\x08\x57\x48\x83\xec\x20\x8b\x81"sv},
    {expeditionAssign, "\x4c\x8d\x42\x08\x4c\x8d\x49\x08\x4d\x3b\xc8\x74"sv},
    {mainTick, mainPrologue},
    {sendText, "\x48\x89\x5c\x24\x10\x44\x89\x44\x24\x18\x57\x48"sv},
    {localMessage, "\x48\x89\x5c\x24\x08\x48\x89\x74\x24\x10\x57\x48"sv},
    {questName, "\x48\x89\x5c\x24\x08\x48\x89\x6c\x24\x10\x48\x89"sv},
    {online, "\x81\xfa\x80\x00\x00\x00\x75\x06\x8b\x91\xbc\x49"sv},
    {joinResult, "\x48\x89\x5c\x24\x10\x48\x89\x6c\x24\x18\x56\x48"sv},
    {joinRoom, "\x40\x53\x56\x41\x54\x48\x83\xec\x30\x8b\xda\x4d"sv},
    {getRecord, "\x40\x57\x48\x81\xec\x30\x01\x00\x00\x83\xb9\x0c"sv},
    {getDefinition, "\x48\x89\x5c\x24\x08\x48\x89\x74\x24\x10\x57\x48"sv},
    {questCategory, "\x8d\x81\x2b\x39\xff\xff\x83\xf8\x01\x77\x06\xb8"sv},
    {canJoin, "\x44\x89\x44\x24\x18\x53\x55\x56\x57\x41\x54\x41"sv},
    {initRecord, "\x48\x89\x5c\x24\x08\x48\x89\x7c\x24\x10\x55\x48"sv},
    {unpackRecord, "\x48\x89\x5c\x24\x08\x48\x89\x6c\x24\x10\x48\x89"sv},
    {accept, "\x40\x53\x57\x41\x57\x48\x83\xec\x50\x48\x8b\xd9"sv},
    {markRescue, "\x88\x91\xd5\x49\x05\x00\x84\xd2\x75\x06\x88\x91"sv},
    {afterRequest, "\x40\x53\x48\x83\xec\x20\x80\xb9\x3b\xae\x00\x00"sv},
    {finishSelection, "\x40\x53\x56\x57\x48\x83\xec\x70\x8b\x81\x6c\x36\x00\x00"sv},
    {approval, "\x40\x53\x48\x83\xec\x20\x80\xb9\x3b\xae\x00\x00"sv},
    {abortRequest, "\x40\x53\x48\x83\xec\x70\x83\xb9\xf0\x2f\x01\x00"sv},
    {isLeader, "\x81\xfa\x80\x00\x00\x00\x75\x06\x8b\x91\xbc\x49"sv},
    {onJoined, "\x48\x89\x5c\x24\x08\x48\x89\x6c\x24\x10\x48\x89"sv},
    {removeCallback, "\x48\x89\x5c\x24\x08\x48\x89\x6c\x24\x10\x48\x89"sv},
    {localOwnsQuest, "\x4c\x8b\x05\x31\x26\x6c\x03\x49\x8b\x88\x58\x02"sv},
};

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

inline bool compatibleBuild() noexcept {
    const auto dos = at<IMAGE_DOS_HEADER>(base);
    if (dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 0 || dos.e_lfanew > 0x1000) return false;
    const auto pe = at<IMAGE_NT_HEADERS64>(base, dos.e_lfanew);
    return pe.Signature == IMAGE_NT_SIGNATURE && pe.FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 &&
           pe.FileHeader.TimeDateStamp == timeStamp && pe.OptionalHeader.SizeOfImage == imageSize;
}

enum class CategoryStatus { Original, QuestLoader, UnknownEntry, InvalidCaller, UnknownOwner };
enum class MainPath { Original, Shared, UnknownEntry, InvalidTarget, ChangedBody };
MainPath inspectMain() noexcept;
struct CategoryProbe {
    // The only variable part of the test fixture is how a code address maps to a module.
    bool (*isPeer)(Address, HMODULE) noexcept;
    Address (*relayTarget)(Address) noexcept;
};
extern const CategoryProbe localCategoryProbe;
CategoryStatus inspectCategory(HMODULE self, const CategoryProbe& probe = localCategoryProbe) noexcept;

struct Features {
    bool keyboard{true};
    bool names{true};
    bool investigations{true};
    bool special{true};
    bool expeditions{true};
    bool operator==(const Features&) const = default;
};
// Published once, before the first enabled update.
inline Features features;

struct Startup {
    MainPath main{};
    CategoryStatus category{};
    Features available{};
    Address blocked{};
    bool operator==(const Startup&) const = default;
};
Startup inspectStartup(HMODULE self, const CategoryProbe& probe = localCategoryProbe) noexcept;

struct StartupSamples {
    Startup previous{};
    unsigned stable{};
    bool observe(const Startup& sample) noexcept {
        stable = sample == previous ? stable + 1 : 1;
        previous = sample;
        return stable >= 3 && !sample.blocked;
    }
};

inline Address mismatch(CategoryStatus category = CategoryStatus::Original,
                        Features* available = nullptr) noexcept {
    for (auto sig : signatures) {
        if (sig.offset == questCategory && category == CategoryStatus::QuestLoader) continue;
        if (!std::memcmp(reinterpret_cast<void*>(base + sig.offset), sig.bytes.data(), sig.bytes.size()))
            continue;
        if (sig.offset == mainTick && inspectMain() == MainPath::Shared) continue;
        if (!available) return sig.offset;
        switch (sig.offset) {
        case keyboardScan: available->keyboard = false; break;
        case questName: available->names = false; break;
        case investigationInit: case investigationFill: case investigationId: case investigationAccept:
            available->investigations = false;
            break;
        case specialAccept: case questMap: available->special = false; break;
        case expeditionFill: case expeditionAssign: available->expeditions = false; break;
        default: return sig.offset;
        }
    }
    const auto calls = [](Address next, Address callee) {
        return at<unsigned char>(base, next - 5) == 0xE8 &&
            next + at<std::int32_t>(base, next - 4) == callee;
    };
    if (!calls(sosReturn, joinResult)) return sosReturn;
    if (!calls(chatReturn, sendText)) return chatReturn;
    if (!calls(finishReturn, finishSelection)) return finishReturn;
    if (!calls(panelReturn, panelDispatch)) return panelReturn;
    if (!calls(prepareReturn, finishPanel)) return prepareReturn;
    if (!calls(keyboardReturn, keyboardScan)) {
        if (!available) return keyboardReturn;
        available->keyboard = false;
    }
    return 0;
}
} // namespace together::mhw
