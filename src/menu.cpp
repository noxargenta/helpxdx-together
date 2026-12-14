#include "game.hpp"
#include "diagnostics.hpp"

#include <atomic>
#include <string_view>

namespace together::mhw {
namespace {
SRWLOCK backLock = SRWLOCK_INIT;
Ms backUntil{};
Resident backContext{};
std::atomic<unsigned> backPulses{};
struct Observation {
    Resident candidate{};
    Ms since{};
    Ms last{};
    unsigned samples{};
    bool ready() const { return samples >= 8 && last - since >= 3000; }
} observed;

std::string_view typeName(Address object) {
    if (!object) return {};
    const auto table = at<Address>(object);
    if (table < base + 0x2E13000 || table >= base + 0x3E78000) return {};
    const auto getter = at<Address>(table, 0x20);
    if (getter < base + 0x1000 || getter >= base + 0x2E12000 ||
        at<std::uint16_t>(getter) != 0x8D48 || at<BYTE>(getter, 2) != 5 ||
        at<BYTE>(getter, 7) != 0xC3) return {};
    const auto dti = getter + 7 + at<std::int32_t>(getter, 3);
    if (dti < base || dti >= base + imageSize - 0x40) return {};
    const auto name = at<Address>(dti, 8);
    if (name < base + 0x2E13000 || name > base + 0x3E78000 - 80) return {};
    auto text = reinterpret_cast<const char*>(name);
    return {text, strnlen(text, 80)};
}

bool closeable(std::string_view name) {
    for (auto prefix : {"uGUIKitchen", "uGUIBoxItem", "uGUIEquip", "uGUIItemMake"})
        if (name.starts_with(prefix)) return true;
    for (auto type : {"uGUIStartMenu", "uGUIItemPouch", "uGUIItemReplace", "uGUIItemShop",
                      "uGUIRingMenu", "uGUIMenuOption", "uGUIOption", "uGUIQuestTop",
                      "uGUIQuestSelect", "uGUIQuestFilter", "uGUITopMenuList"})
        if (name == type) return true;
    return false;
}

bool sameTown(const Resident& r, Address manager) {
    const auto pl = singleton(player);
    const auto stage = singleton(area);
    return r.window && manager && manager == r.manager && pl && stage &&
        at<Address>(pl, 0x50) == r.hunter && at<Address>(manager, 0x13FD0) == r.widget &&
        at<unsigned>(stage, 0xD328) == r.areaId;
}

Resident candidate(Party party, Address hunter) {
    const auto manager = singleton(gui);
    const auto stage = singleton(area);
    if (!manager || !hunter || !stage || !party.valid()) return {};
    const auto count = at<unsigned>(manager, 0x268);
    const auto objects = at<Address>(manager, 0x278);
    const auto widget = at<Address>(manager, 0x13FD0);
    if (!objects || !widget || !count || count > 2048 || count > at<unsigned>(manager, 0x26C)) return {};
    Resident r{};
    for (unsigned i = 0; i < count; ++i) {
        const auto o = at<Address>(objects, i * sizeof(Address));
        const auto name = typeName(o);
        if (name == "uGUIQuestPrepare" && ((at<unsigned>(o, 0x14) & 3u) ||
                                         (at<unsigned>(o, 0x0C) & 0xEu))) return {};
        if (name != "uGUICommonSaveLoad") continue;
        if (r.window || at<unsigned>(o, 0x14) != 0xB || at<unsigned>(o, 0x0C) != 8) return {};
        r = {manager, hunter, o, widget, party, at<unsigned>(stage, 0xD328), at<unsigned>(o, 8)};
    }
    if (r.window) r.stamp = saveStamp(party.me);
    return r;
}
}

// Main-thread observation only, outside of a follow attempt. An incoming offer
// cannot become eligible by spending its timeout behind a newly opened window.
void observeMenus(Party party, Address hunter, Ms tick) {
    if (!party.valid() || !hunter) {
        observed = {};
        return;
    }
    if (tick - observed.last < 250 && observed.samples) return;
    const auto r = candidate(party, hunter);
    if (!r.window || !r.stamp.modified || !r.stamp.size || r != observed.candidate ||
        tick - observed.last > 750) {
        observed = {r, tick, tick, 1};
        return;
    }
    observed.last = tick;
    ++observed.samples;
}

Resident residentBeforeOffer() noexcept {
    if (observed.ready() && tickMs() - observed.last <= 750) return observed.candidate;
    return {};
}

const char* observationReason() noexcept {
    if (!observed.candidate.window) return "SOS check - no resident save window candidate";
    const auto stamp = observed.candidate.stamp;
    if (!stamp.modified || !stamp.size) return "SOS check - save metadata unavailable";
    if (tickMs() - observed.last > 750) return "SOS check - save observation interrupted";
    return "SOS check - save observation too short or changed";
}

void logObservation(Hunt hunt, Ms now, bool accepted) noexcept {
    const auto& candidate = observed.candidate;
    const auto gap = observed.samples ? static_cast<long long>(now - observed.last) : -1LL;
    const bool metadata = candidate.stamp.size && candidate.stamp.modified;
    logHunt(hunt,
        "save observation candidate=%d accepted=%d samples=%u stable_ms=%llu gap_ms=%lld metadata=%s rno=%X",
        candidate.window != 0, accepted, observed.samples,
        static_cast<unsigned long long>(observed.last - observed.since), gap,
        !candidate.window ? "not_checked" : metadata ? "available" : "unavailable", candidate.rno);
}

Menu menuState(Address manager, MenuDetail* detail, const Resident* resident) {
    if (detail) *detail = {};
    if (!manager) return Menu::Wait;
    const auto count = at<unsigned>(manager, 0x268);
    const auto cap = at<unsigned>(manager, 0x26C);
    const auto objects = at<Address>(manager, 0x278);
    if (!objects || !count || count > cap || count > 2048) return Menu::Wait;
    auto result = Menu::None;
    bool matched = false;
    for (unsigned i = 0; i < count; ++i) {
        const auto object = at<Address>(objects, i * sizeof(Address));
        const auto name = typeName(object);
        const bool protectedWindow = name == "uGUICommonSaveLoad" || name == "uGUIQuestPrepare";
        if (!protectedWindow && !closeable(name)) continue;
        // UnitParam may outlive Move and Draw. It can veto an unsafe join,
        // but by itself must never cause a back key press.
        const auto flags = at<unsigned>(object, 0x14);
        const auto param = at<unsigned>(object, 0x0C);
        if (name == "uGUICommonSaveLoad" && resident && resident->window) {
            const auto rno = at<unsigned>(object, 8);
            if (!matched && sameTown(*resident, manager) && object == resident->window &&
                flags == 0xB && param == 8 && rno == resident->rno) {
                if (saveStamp(resident->party.me) == resident->stamp) {
                    matched = true;
                    continue;
                }
                if (detail) *detail = {"save metadata changed", flags, param, rno};
                return Menu::Wait;
            }
            if (detail) *detail = {name, flags, param, rno};
            return Menu::Wait;
        }
        const bool active = (flags & 3u) != 0;
        const bool guard = protectedWindow && (param & 0xEu);
        if (!active && !guard) continue;
        if (detail) *detail = {name, flags, param, at<unsigned>(object, 8)};
        if (protectedWindow) return Menu::Wait;
        result = Menu::Back;
    }
    if (resident && resident->window && !matched) {
        if (detail) *detail = {"save object changed"};
        return Menu::Wait;
    }
    return result;
}

void requestBack(const Resident& resident) noexcept {
    AcquireSRWLockExclusive(&backLock);
    backContext = resident;
    backUntil = tickMs() + 120;
    ReleaseSRWLockExclusive(&backLock);
}

void cancelBack() noexcept {
    AcquireSRWLockExclusive(&backLock);
    backUntil = 0;
    ReleaseSRWLockExclusive(&backLock);
}
unsigned backPulseCount() noexcept { return backPulses.load(); }

void keyboardUpdated(Address keyboard) {
    // The game's keyboard scan has just finished. Pulse only the mapped back key
    // for this frame. No OS input, confirmation or departure action.
    AcquireSRWLockExclusive(&backLock);
    const auto deadline = backUntil;
    const auto context = backContext;
    backUntil = 0;
    ReleaseSRWLockExclusive(&backLock);
    if (!deadline || deadline < tickMs() || !keyboard) return;
    if (!idle(singleton(network), singleton(quest)) ||
        menuState(singleton(gui), nullptr, &context) != Menu::Back) return;
    const auto index = at<BYTE>(keyboard, 0x38 + 1); // Key.Escape
    if (!index) return;
    const auto bit = 1U << (index & 31);
    const Address word = (index >> 5) * sizeof(unsigned);
    for (auto offset : {0x138u, 0x178u, 0x1B8u}) {
        const auto p = word + offset;
        set(keyboard, p, at<unsigned>(keyboard, p) | bit);
    }
    ++backPulses;
}
} // namespace together::mhw
