#pragma once

#include "record.hpp"
#include "steam.hpp"
#include "hooks.hpp"
#include <atomic>

namespace together::mhw {
inline std::atomic<unsigned> departureEvents{}, cancelEvents{}, manualSelections{};
void log(const char* event, std::uint32_t code = 0) noexcept;

using MainUpdate = void (*)(Address);
using ChatSend = void (*)(Address, const char*, int);
using JoinResult = bool (*)(Address, unsigned, unsigned);
using RecordForUi = Address (*)(Address, int);

void update();
void logCapabilities() noexcept;
bool handleChat(Address sender, const char* value);
void command(Command cmd);
void observeSelection(Address net, unsigned index);
Address validationRecord(Address ui, int index) noexcept;
bool inSession(Address net, unsigned slot) noexcept;
unsigned currentNumber(Address q) noexcept;
bool inTown() noexcept;
bool idle(Address net, Address q) noexcept;
bool standby(Address net, Address q, Hunt hunt) noexcept;
// Main-thread detail for the most recent eligibility, submit or poll call.
enum class NativeFailure {
    None, FollowUnavailable, CategoryUnknown, RecordMismatch, InvestigationMissing,
    InvestigationMismatch, DefinitionMissing, EligibilityRejected, HunterBusy,
    RoomChanged, WindowChanged, ContextChanged, ScreenMissing, CallbackBusy,
    OriginalJoinActive, SavePending, ListenerBusy, SelectionFailed, NotQueued,
    AreaChanged, HallChanged, Departed, Cancelled, ManualSelection, QuestStateChanged,
    SelectionChanged, DifferentRoom, ApprovalChanged, ApprovalDenied, CallbackRejected,
    WatchExpired, PanelNotVisible, PanelNoCallback, PanelPrepareBlocked,
    PanelSelectionChanged, PanelMenuBlocked, PanelTransitionFault, PanelUnexpectedStep
};
NativeFailure nativeFailure() noexcept;
bool eligible(Address q, Hunt hunt, const QuestRecord& record);
enum class JoinProgress { None, Waiting, Panel, Ready, Failed, Unconfirmed, Delayed };
bool residualRequest(Address net, Address q, Party party, Ms now);
bool joinDelayed() noexcept;
JoinProgress pollJoin(Address net, Address q, Ms now, Party party);
Notice observeFollow(Address net, Address q, Party party, Ms now);
void stopTracking(Address net);
Hunt followHunt() noexcept;
void logNativeHistory() noexcept;
void logLocalState(Hunt hunt, Address net, Address q, const char* origin, Ms elapsed);
void observeHost(Hunt hunt, Address net, Address q, Ms now);
bool requestPending() noexcept;
enum class Menu { None, Back, Wait };
// Main-thread snapshot. Only values leave the scan, never GUI pointers.
struct QuestUi {
    struct Window {
        unsigned rows, instances, flags, param, rno, active;
        bool operator==(const Window&) const = default;
    };
    bool valid;
    Window prepare, select;
    constexpr bool prepareActive() const noexcept { return valid && prepare.active != 0; }
    bool operator==(const QuestUi&) const = default;
};
QuestUi observeQuestUi(Address manager) noexcept;
struct SelectionWindow {
    Address object{};
    unsigned named{}, tables{}, unnamed{}, conflicts{}, duplicates{};
    bool valid{};
    unsigned candidates() const noexcept { return named + unnamed + conflicts; }
    const char* method() const noexcept {
        if (!object) return "none";
        return unnamed ? "native_table" : "type_and_table";
    }
    const char* reason() const noexcept {
        if (!valid) return "invalid_list";
        if (conflicts) return "type_conflict";
        if (tables > 1 || named + unnamed > 1) return "multiple";
        if (!tables) return named ? "table_mismatch" : "missing";
        return unnamed ? "native_table" : "ready";
    }
};
SelectionWindow findSelection(Address manager) noexcept;
inline Address selectionScreen(Address manager) noexcept { return findSelection(manager).object; }
void logSelection(Hunt hunt, const char* phase, const SelectionWindow& selection, Ms elapsed = 0) noexcept;
struct MenuDetail {
    std::string_view name{};
    unsigned flags{};
    unsigned param{};
    unsigned rno{};
    Address object{};
    bool operator==(const MenuDetail&) const = default;
};
struct SaveStamp {
    Id modified{};
    Id size{};
    bool operator==(const SaveStamp&) const = default;
};
SaveStamp saveStamp(Id me) noexcept;
struct Resident {
    struct Window {
        Address object{};
        unsigned rno{};
        bool operator==(const Window&) const = default;
    };
    Address manager{}, hunter{}, window{}, widget{};
    Party party{};
    unsigned areaId{}, rno{};
    SaveStamp stamp{};
    // Sorted by object so GUI-list reordering cannot change a stable sample.
    // window and rno mirror the first entry for single-window callers.
    static constexpr unsigned limit = 4;
    unsigned count{};
    std::array<Window, limit> windows{};
    bool operator==(const Resident&) const = default;
};
void observeMenus(Party party, Address hunter, Ms tick);
Resident residentBeforeOffer() noexcept;
const char* observationReason() noexcept;
void logObservation(Hunt hunt, Ms now, bool accepted) noexcept;
void logMenuSnapshot(Hunt hunt, Address manager) noexcept;
bool submit(Address net, Address q, Hunt hunt, const QuestRecord& record, const Resident& resident,
            Party party, bool& attempted);
Menu menuState(Address manager, MenuDetail* detail = nullptr, const Resident* resident = nullptr,
               Address joinedScreen = 0);
void requestBack(const Resident& resident, const MenuDetail& target) noexcept;
void cancelBack() noexcept;
unsigned backPulseCount() noexcept;
void keyboardUpdated(Address keyboard);

} // namespace together::mhw
