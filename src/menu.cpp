#include "game.hpp"
#include "diagnostics.hpp"

#include <algorithm>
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

struct MenuScan {
    Resident saves{};
    MenuDetail unknown{}, prepare{}, back{}, unsettled{};
    unsigned rows{}, capacity{}, saveRows{}, prepareRows{}, duplicates{}, silent{};
    unsigned closeableRows{}, closeableB8{}, backgroundRows{}, activeRows{}, uncertainRows{};
    bool valid{}, overflow{}, menuOverflow{};

    const char* reason() const {
        if (!valid) return "invalid_list";
        if (overflow) return "too_many_save_windows";
        if (!unknown.name.empty()) return "unknown_save_state";
        if (!prepare.name.empty()) return "quest_prepare";
        if (menuOverflow) return "too_many_menus";
        if (!saves.widget) return "missing_widget";
        if (!saves.count) return "no_resident_save";
        return "ok";
    }

    // Store object and type together so that address reuse with another class
    // cannot inherit the old object's status. GUI list order is immaterial.
    static auto menuPosition(const Resident& sample, Address object) {
        return std::lower_bound(sample.menus.begin(), sample.menus.begin() + sample.menuCount,
            object, [](const Resident::MenuKey& key, Address value) { return key.object < value; });
    }

    void rememberMenu(Resident::MenuKey key) {
        auto& list = saves.menus;
        auto& count = saves.menuCount;
        const auto pos = menuPosition(saves, key.object) - list.cbegin();
        if (pos < count && list[pos] == key) return;
        if (count == list.size() || (pos < count && list[pos].object == key.object)) {
            menuOverflow = true;
            return;
        }
        std::move_backward(list.begin() + pos, list.begin() + count, list.begin() + count + 1);
        list[pos] = key;
        ++count;
    }

    void classifyMenu(const MenuDetail& d, const Resident* baseline, const Hunt* report) {
        if (!(d.flags & 3u)) return;
        ++closeableRows;
        const bool ordinary = d.param == 8 && !d.rno && (d.flags == 0xB || d.flags == 0x1B);
        const Resident::MenuKey key{d.object, at<Address>(d.object)};
        if (ordinary) rememberMenu(key);
        if (ordinary && d.flags == 0xB) {
            ++closeableB8;
            if (baseline) {
                const auto pos = menuPosition(*baseline, key.object);
                if (pos != baseline->menus.begin() + baseline->menuCount && *pos == key) {
                    ++backgroundRows;
                    return;
                }
            }
        }
        // B/8/0 was present on all 41 idle rows in both 0.1.10 clients.
        // A new or ambiguous B object is never an Escape target.
        const bool uncertain = d.flags == 0xB;
        if (uncertain) {
            if (unsettled.name.empty()) unsettled = d;
            ++uncertainRows;
        } else {
            back = d;
            ++activeRows;
        }
        if (report && (uncertain ? uncertainRows : activeRows) <= 4)
            logHunt(*report, "closeable window %.*s flags=%X param=%X rno=%X state=%s",
                    static_cast<int>(d.name.size()), d.name.data(), d.flags, d.param, d.rno,
                    !uncertain ? "active" : !ordinary ? "unknown" : baseline ? "unseen" : "unsampled");
    }

    // Deduplicate by identity, not by RNO (several instances can have RNO 0).
    const char* addPrepare(const MenuDetail& d) {
        // Both idle clients had B/8/0. The leader's actual standby had 1B/8/0.
        // A matching row is only a candidate until the pre-offer sample is checked.
        if (d.flags != 0xB || d.param != 8 || d.rno != 0 ||
            (saves.prepare && saves.prepare != d.object)) {
            prepare = d;
            return "blocking";
        }
        if (saves.prepare) {
            ++duplicates;
            return "duplicate";
        }
        saves.prepare = d.object;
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

// Use one classification for idle sampling, join checks, diagnostics and Back.
// Never stop at the first save object: another protected window may follow.
MenuScan scanMenus(Address manager, const Hunt* report = nullptr, const Resident* baseline = nullptr) {
    MenuScan scan{};
    if (!manager) return scan;
    scan.rows = at<unsigned>(manager, 0x268);
    scan.capacity = at<unsigned>(manager, 0x26C);
    const auto objects = at<Address>(manager, 0x278);
    if (!objects || !scan.rows || scan.rows > 2048 || scan.rows > scan.capacity) return scan;
    scan.valid = true;
    scan.saves.manager = manager;
    scan.saves.widget = at<Address>(manager, 0x13FD0);
    if (baseline && !sameTown(*baseline, manager)) baseline = nullptr;
    for (unsigned i = 0; i < scan.rows; ++i) {
        const auto object = at<Address>(objects, i * sizeof(Address));
        const auto name = typeName(object);
        const bool save = name == "uGUICommonSaveLoad";
        const bool prepare = name == "uGUIQuestPrepare";
        if (!save && !prepare && !closeable(name)) continue;
        const MenuDetail d{name, at<unsigned>(object, 0x14), at<unsigned>(object, 0x0C),
                           at<unsigned>(object, 8), object};
        if (!save && !prepare) {
            scan.classifyMenu(d, baseline, report);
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
        if (report && scan.saveRows + scan.prepareRows <= 8)
            logHunt(*report, "protected window %.*s flags=%X param=%X rno=%X state=%s",
                            static_cast<int>(name.size()), name.data(), d.flags, d.param, d.rno, state);
    }
    return scan;
}

Resident candidate(Party party, Address hunter, const char*& reason) {
    auto scan = scanMenus(singleton(gui));
    reason = scan.reason();
    auto& r = scan.saves;
    if (!scan.valid || !r.widget || !r.count || scan.menuOverflow || !scan.unknown.name.empty() ||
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
    const auto& candidate = observed.candidate;
    const auto gap = observed.samples ? static_cast<long long>(now - observed.last) : -1LL;
    const bool metadata = candidate.stamp.size && candidate.stamp.modified;
    logHunt(hunt,
        "save observation candidate=%d accepted=%d samples=%u stable_ms=%llu gap_ms=%lld metadata=%s rno=%X resident_count=%u reason=%s prepare_sample=%d menu_sample=%u",
        candidate.window != 0, accepted, observed.samples,
        static_cast<unsigned long long>(observed.last - observed.since), gap,
        !candidate.window ? "not_checked" : metadata ? "available" : "unavailable", candidate.rno,
        candidate.count, observed.reason, candidate.prepare != 0, candidate.menuCount);
}

void logMenuSnapshot(Hunt hunt, Address manager, const Resident* baseline) noexcept {
    const auto scan = scanMenus(manager, &hunt, baseline);
    logHunt(hunt, "menu snapshot gui_valid=%d rows=%u capacity=%u widget=%d save_rows=%u resident_count=%u "
                  "duplicates=%u prepare_rows=%u silent=%u reason=%s truncated=%d "
                  "prepare_candidate=%d closeable_rows=%u closeable_b8=%u background=%u active=%u uncertain=%u",
            scan.valid, scan.rows, scan.capacity, scan.saves.widget != 0, scan.saveRows,
            scan.saves.count, scan.duplicates, scan.prepareRows, scan.silent, scan.reason(),
            scan.saveRows + scan.prepareRows > 8 || scan.activeRows > 4 || scan.uncertainRows > 4,
            scan.saves.prepare != 0, scan.closeableRows, scan.closeableB8,
            scan.backgroundRows, scan.activeRows, scan.uncertainRows);
}

Menu menuState(Address manager, MenuDetail* detail, const Resident* resident) {
    if (detail) *detail = {};
    const auto scan = scanMenus(manager, nullptr, resident);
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
    if (resident && resident->window) {
        if (saves.prepare != resident->prepare) return wait({"prepare object changed"});
    } else if (saves.prepare) {
        return wait({"uGUIQuestPrepare", 0xB, 8, 0});
    }
    if (saves.count && (!resident || !resident->window))
        return wait({"uGUICommonSaveLoad", 0xB, 8, saves.rno});
    if (scan.menuOverflow) return wait({"too many menus"});
    if (!scan.unsettled.name.empty()) return wait(scan.unsettled);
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
