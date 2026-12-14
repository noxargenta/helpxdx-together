#include "game.hpp"

#include <atomic>
#include <string_view>

namespace together::mhw {
namespace {
std::atomic<Ms> backUntil{};
std::atomic<unsigned> backPulses{};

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
}

Menu menuState(Address manager, MenuDetail* detail) {
    if (detail) *detail = {};
    if (!manager) return Menu::Wait;
    const auto count = at<unsigned>(manager, 0x268);
    const auto cap = at<unsigned>(manager, 0x26C);
    const auto objects = at<Address>(manager, 0x278);
    if (!objects || !count || count > cap || count > 2048) return Menu::Wait;
    auto result = Menu::None;
    for (unsigned i = 0; i < count; ++i) {
        const auto object = at<Address>(objects, i * sizeof(Address));
        const auto name = typeName(object);
        const bool protectedWindow = name == "uGUICommonSaveLoad" || name == "uGUIQuestPrepare";
        if (!protectedWindow && !closeable(name)) continue;
        // UnitParam may outlive Move and Draw. It can veto an unsafe join,
        // but by itself must never cause a back key press.
        const auto flags = at<unsigned>(object, 0x14);
        const auto param = at<unsigned>(object, 0x0C);
        const bool active = (flags & 3u) != 0;
        const bool guard = protectedWindow && (param & 0xEu);
        if (!active && !guard) continue;
        if (detail) *detail = {name, flags, param};
        if (protectedWindow) return Menu::Wait;
        result = Menu::Back;
    }
    return result;
}

void requestBack() noexcept {
    backUntil.store(tickMs() + 120);
}

void cancelBack() noexcept { backUntil.store(0); }
unsigned backPulseCount() noexcept { return backPulses.load(); }

void keyboardUpdated(Address keyboard) {
    // The game's keyboard scan has just finished. Pulse only the mapped back key
    // for this frame. No OS input, confirmation or departure action.
    if (!backUntil.load()) return;
    auto deadline = backUntil.exchange(0);
    if (!deadline || deadline < tickMs() || !keyboard) return;
    if (!idle(singleton(network), singleton(quest)) || menuState(singleton(gui)) != Menu::Back) return;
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
