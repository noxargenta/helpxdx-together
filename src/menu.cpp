#include "game.hpp"
#include "diagnostics.hpp"

#include <atomic>
#include <string_view>

namespace together::mhw {
namespace {
SRWLOCK backLock = SRWLOCK_INIT;
Ms backUntil{};
Resident backContext{};
MenuDetail backTarget{};
std::atomic<unsigned> backPulses{};
struct Observation {
    Resident candidate{};
    Ms since{};
    Ms last{};
    unsigned samples{};
    const char* reason{"no_sample"};
    bool ready() const { return samples >= 8 && last - since >= 3000; }
} observed;

std::string_view readTypeName(Address object) {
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

// Some plugins wrap the type-name getter. The original game table still
// identifies this class. Never override a conflicting non-empty type name.
std::string_view typeName(Address object) {
    const auto name = readTypeName(object);
    if (name.empty() && object && at<Address>(object) == base + questSelectTable)
        return "uGUIQuestSelect";
    return name;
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

struct GuiList {
    Address objects{};
    unsigned rows{}, capacity{};

    explicit GuiList(Address manager) {
        if (!manager) return;
        rows = at<unsigned>(manager, 0x268);
        capacity = at<unsigned>(manager, 0x26C);
        objects = at<Address>(manager, 0x278);
    }
    bool valid() const { return objects && rows && rows <= 2048 && rows <= capacity; }
    Address operator[](unsigned i) const { return at<Address>(objects, i * sizeof(Address)); }
};

// A confirmed standby showed 1B/8/0. Other non-idle combinations are
// useful diagnostics, but are not evidence of a successful local standby.
constexpr unsigned questWindowRank(unsigned flags, unsigned param, unsigned rno) {
    if (flags == 0x1B && param == 8 && !rno) return 3;
    if (flags == 0xB && param == 8 && !rno) return 1;
    return flags || param || rno ? 2u : 0u;
}

void observeWindow(QuestUi::Window& window, const GuiList& list, unsigned index, Address object) {
    ++window.rows;
    // Duplicate registrations share an object. Avoid allocating a set for
    // the common case of exactly one object of each type.
    if (window.instances) {
        for (unsigned j = 0; j < index; ++j)
            if (list[j] == object) return;
    }
    ++window.instances;
    const auto flags = at<unsigned>(object, 0x14);
    const auto param = at<unsigned>(object, 0x0C);
    const auto rno = at<unsigned>(object, 8);
    const auto rank = questWindowRank(flags, param, rno);
    if (rank == 3) ++window.active;
    // Prefer active over unknown over background. Break ties by value to
    // keep the snapshot stable when the game reorders the GUI list.
    const auto prior = questWindowRank(window.flags, window.param, window.rno);
    if (std::array{rank, flags, param, rno} > std::array{prior, window.flags, window.param, window.rno}) {
        window.flags = flags;
        window.param = param;
        window.rno = rno;
    }
}

struct MenuScan {
    Resident saves{};
    MenuDetail unknown{}, prepare{}, back{};
    unsigned rows{}, capacity{}, saveRows{}, prepareRows{}, duplicates{}, silent{};
    unsigned closeableRows{}, closeableB8{}, backgroundRows{}, activeRows{}, uncertainRows{};
    bool valid{}, overflow{}, idlePrepare{};

    const char* reason() const {
        if (!valid) return "invalid_list";
        if (overflow) return "too_many_save_windows";
        if (!unknown.name.empty()) return "unknown_save_state";
        if (!prepare.name.empty()) return "quest_prepare";
        if (!saves.widget) return "missing_widget";
        if (!saves.count) return "no_resident_save";
        return "ok";
    }

    // Ordinary B rows are diagnostic only. They must neither reset save
    // observation nor trigger a key press when a screen is reconstructed.
    void classifyMenu(const MenuDetail& d, const Hunt* report) {
        if (!(d.flags & 3u)) return;
        ++closeableRows;
        if (d.flags == 0xB && d.param == 8 && !d.rno) {
            ++closeableB8;
            ++backgroundRows;
            return;
        }
        const bool uncertain = d.flags == 0xB;
        if (uncertain) {
            ++uncertainRows;
        } else {
            back = d;
            ++activeRows;
        }
        if (verboseTraceEnabled() && report && (uncertain ? uncertainRows : activeRows) <= 4)
            logHunt(*report, "closeable window %.*s flags=%X param=%X rno=%X state=%s",
                    static_cast<int>(d.name.size()), d.name.data(), d.flags, d.param, d.rno,
                    uncertain ? "advisory" : "active");
    }

    const char* addPrepare(const MenuDetail& d) {
        // An active or unknown row always wins, even if a later row is idle.
        if (d.flags != 0xB || d.param != 8 || d.rno != 0) {
            prepare = d;
            return "blocking";
        }
        idlePrepare = true;
        return "idle_candidate";
    }

    const char* addSave(Address object, const MenuDetail& d) {
        auto& windows = saves.windows;
        unsigned pos = 0;
        while (pos < saves.count && windows[pos].object < object) ++pos;
        if (pos < saves.count && windows[pos].object == object) {
            if (windows[pos].rno != d.rno) {
                unknown = d;
                return "unknown";
            }
            ++duplicates;
            return "duplicate";
        }
        if (saves.count == Resident::limit) {
            overflow = true;
            unknown = d;
            return "overflow";
        }
        for (unsigned i = saves.count; i > pos; --i) windows[i] = windows[i - 1];
        windows[pos] = {object, d.rno};
        ++saves.count;
        saves.window = windows[0].object;
        saves.rno = windows[0].rno;
        return "resident";
    }
};

bool closedSelection(Address object) {
    if (at<Address>(object) != base + questSelectTable ||
        at<int>(object, 0x28F0) || at<Address>(object, 0x2980)) return false;
    // A closed selector can retain the completed native 0 -> 2 -> 4 -> 5
    // transition after cancellation. Intermediate and unknown steps still block.
    const auto step = at<int>(object, 0x366C);
    return step == 0 || step == 5;
}

// Use one classification for idle sampling, join checks, diagnostics and Back.
// Never stop at the first save object: another protected window may follow.
MenuScan scanMenus(Address manager, const Hunt* report = nullptr, Address joinedScreen = 0) {
    MenuScan scan{};
    const GuiList list(manager);
    scan.rows = list.rows;
    scan.capacity = list.capacity;
    if (!list.valid()) return scan;
    scan.valid = true;
    scan.saves.manager = manager;
    scan.saves.widget = at<Address>(manager, 0x13FD0);
    for (unsigned i = 0; i < scan.rows; ++i) {
        const auto object = list[i];
        const auto name = typeName(object);
        const bool save = name == "uGUICommonSaveLoad";
        const bool prepare = name == "uGUIQuestPrepare";
        if (!save && !prepare && !closeable(name)) continue;
        const MenuDetail d{name, at<unsigned>(object, 0x14), at<unsigned>(object, 0x0C),
                           at<unsigned>(object, 8), object};
        if (!save && !prepare) {
            // A closed select window can remain registered even before a join.
            // Do not send Back to that window or to our own completion screen.
            if (name == "uGUIQuestSelect" && d.flags == 9 && d.param == 8 && !d.rno &&
                (object == joinedScreen || closedSelection(object))) {
                ++scan.closeableRows;
                ++scan.backgroundRows;
                if (verboseTraceEnabled() && report)
                    logHunt(*report, "selection window 9/8/0 state=background step=%d", at<int>(object, 0x366C));
                continue;
            }
            scan.classifyMenu(d, report);
            continue;
        }
        if (save) ++scan.saveRows;
        else ++scan.prepareRows;
        const char* state;
        if (!d.flags && !d.param) {
            ++scan.silent;
            state = "silent";
        } else if (prepare) {
            state = scan.addPrepare(d);
        } else if (d.flags == 0xB && d.param == 8) {
            state = scan.addSave(object, d);
        } else {
            scan.unknown = d;
            state = "unknown";
        }
        if (verboseTraceEnabled() && report && scan.saveRows + scan.prepareRows <= 8)
            logHunt(*report, "protected window %.*s flags=%X param=%X rno=%X state=%s",
                            static_cast<int>(name.size()), name.data(), d.flags, d.param, d.rno, state);
    }
    return scan;
}

Resident candidate(Party party, Address hunter, const char*& reason) {
    auto scan = scanMenus(singleton(gui));
    reason = scan.reason();
    auto& r = scan.saves;
    if (!scan.valid || !r.widget || !r.count || !scan.unknown.name.empty() ||
        !scan.prepare.name.empty()) return {};
    const auto stage = singleton(area);
    if (!stage) {
        reason = "missing_area";
        return {};
    }
    r.hunter = hunter;
    r.party = party;
    r.areaId = at<unsigned>(stage, 0xD328);
    r.stamp = saveStamp(party.me);
    if (!r.stamp.modified || !r.stamp.size) reason = "metadata_unavailable";
    return r;
}
}

QuestUi observeQuestUi(Address manager) noexcept {
    QuestUi ui{};
    const GuiList list(manager);
    if (!list.valid()) return ui;
    ui.valid = true;
    for (unsigned i = 0; i < list.rows; ++i) {
        const auto object = list[i];
        const auto name = typeName(object);
        if (name == "uGUIQuestPrepare") observeWindow(ui.prepare, list, i, object);
        else if (name == "uGUIQuestSelect") observeWindow(ui.select, list, i, object);
    }
    return ui;
}

SelectionWindow findSelection(Address manager) noexcept {
    SelectionWindow result{};
    const GuiList list(manager);
    if (!list.valid()) return result;
    result.valid = true;
    Address originalObject{};
    for (unsigned i = 0; i < list.rows; ++i) {
        const auto obj = list[i];
        if (!obj) continue;
        const auto name = readTypeName(obj);
        const bool matches = name == "uGUIQuestSelect";
        const bool original = at<Address>(obj) == base + questSelectTable;
        if (!matches && !original) continue;
        bool duplicate = false;
        for (unsigned j = 0; j < i; ++j) {
            if (list[j] == obj) { duplicate = true; break; }
        }
        if (duplicate) {
            ++result.duplicates;
            continue;
        }
        if (matches) ++result.named;
        if (original) {
            ++result.tables;
            originalObject = obj;
            if (name.empty()) ++result.unnamed;
            else if (!matches) ++result.conflicts;
        }
    }
    // A duplicated registration of one object is harmless. Distinct
    // instances, even one identified by name alone, are ambiguous.
    if (result.tables == 1 && !result.conflicts && result.named + result.unnamed == 1)
        result.object = originalObject;
    return result;
}

void logSelection(Hunt hunt, const char* phase, const SelectionWindow& selection, Ms elapsed) noexcept {
    logHunt(hunt, "selection screen %s reason=%s method=%s name_readable=%d table_match=%d "
                  "candidates=%u duplicates=%u named=%u native_tables=%u unnamed=%u conflicts=%u "
                  "wait_ms=%llu result=%s",
            phase, selection.reason(), selection.method(), selection.named || selection.conflicts,
            selection.tables != 0, selection.candidates(), selection.duplicates, selection.named,
            selection.tables, selection.unnamed, selection.conflicts, elapsed,
            selection.object ? "identified" : "unavailable");
}

// Main-thread observation only, outside of a follow attempt. An incoming offer
// cannot become eligible by spending its timeout behind a newly opened window.
void observeMenus(Party party, Address hunter, Ms tick) {
    if (!party.valid() || !hunter) {
        observed = {};
        return;
    }
    if (tick - observed.last < 250 && observed.samples) return;
    const char* reason{};
    const auto r = candidate(party, hunter, reason);
    if (!r.window || !r.stamp.modified || !r.stamp.size || r != observed.candidate ||
        tick - observed.last > 750) {
        observed = {r, tick, tick, 1, reason};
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
    if (!verboseTraceEnabled()) return;
    const auto& candidate = observed.candidate;
    const auto gap = observed.samples ? static_cast<long long>(now - observed.last) : -1LL;
    const bool metadata = candidate.stamp.size && candidate.stamp.modified;
    logHunt(hunt,
        "save observation candidate=%d accepted=%d samples=%u stable_ms=%llu gap_ms=%lld metadata=%s rno=%X resident_count=%u reason=%s",
        candidate.window != 0, accepted, observed.samples,
        static_cast<unsigned long long>(observed.last - observed.since), gap,
        !candidate.window ? "not_checked" : metadata ? "available" : "unavailable", candidate.rno,
        candidate.count, observed.reason);
}

void logMenuSnapshot(Hunt hunt, Address manager) noexcept {
    if (!verboseTraceEnabled()) return;
    const auto scan = scanMenus(manager, &hunt);
    logHunt(hunt, "menu snapshot gui_valid=%d rows=%u capacity=%u widget=%d save_rows=%u resident_count=%u "
                  "duplicates=%u prepare_rows=%u silent=%u reason=%s truncated=%d "
                  "prepare_candidate=%d closeable_rows=%u closeable_b8=%u background=%u active=%u uncertain=%u",
            scan.valid, scan.rows, scan.capacity, scan.saves.widget != 0, scan.saveRows,
            scan.saves.count, scan.duplicates, scan.prepareRows, scan.silent, scan.reason(),
            scan.saveRows + scan.prepareRows > 8 || scan.activeRows > 4 || scan.uncertainRows > 4,
            scan.idlePrepare, scan.closeableRows, scan.closeableB8,
            scan.backgroundRows, scan.activeRows, scan.uncertainRows);
}

Menu menuState(Address manager, MenuDetail* detail, const Resident* resident, Address joinedScreen) {
    if (detail) *detail = {};
    const auto scan = scanMenus(manager, nullptr, joinedScreen);
    const auto& saves = scan.saves;
    auto wait = [detail](MenuDetail d) {
        if (detail) *detail = d;
        return Menu::Wait;
    };
    if (!scan.valid) return Menu::Wait;
    if (!scan.unknown.name.empty()) return wait(scan.unknown);
    if (resident && resident->window) {
        // Check the complete save set before any temporary blocker. A different
        // set invalidates this offer even when a prepare window is also visible.
        if (!sameTown(*resident, manager) || !saves.count ||
            saves.count != resident->count || saves.windows != resident->windows)
            return wait({"save object changed"});
        if (!resident->stamp.modified || !resident->stamp.size ||
            saveStamp(resident->party.me) != resident->stamp)
            return wait({"save metadata changed", 0xB, 8, saves.rno});
    }
    if (!scan.prepare.name.empty()) return wait(scan.prepare);
    if (saves.count && (!resident || !resident->window))
        return wait({"uGUICommonSaveLoad", 0xB, 8, saves.rno});
    if (scan.back.name.empty()) return Menu::None;
    if (detail) *detail = scan.back;
    return Menu::Back;
}

void requestBack(const Resident& resident, const MenuDetail& target) noexcept {
    AcquireSRWLockExclusive(&backLock);
    backContext = resident;
    backTarget = target;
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
    if (!deadline) {
        ReleaseSRWLockExclusive(&backLock);
        return;
    }
    const auto context = backContext;
    const auto target = backTarget;
    backUntil = 0;
    ReleaseSRWLockExclusive(&backLock);
    if (deadline < tickMs() || !keyboard) return;
    MenuDetail current{};
    if (!idle(singleton(network), singleton(quest)) ||
        menuState(singleton(gui), &current, &context) != Menu::Back || current != target) return;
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
