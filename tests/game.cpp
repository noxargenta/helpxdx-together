#include "game.hpp"
#include "diagnostics.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace together;
using namespace together::mhw;

namespace {
unsigned checks{};
#define REQUIRE(x) do { ++checks; if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

std::vector<BYTE> image(imageSize), netMem(0x600000), qMem(0x30000), guiMem(0x20000);
Address net = reinterpret_cast<Address>(netMem.data());
Address q = reinterpret_cast<Address>(qMem.data());
Address manager = reinterpret_cast<Address>(guiMem.data());
Address playerObject, entry, fields, definition, keyboard, object;
std::vector<std::string> messages;
std::vector<bool> priority;
std::vector<std::string> diagnostics;
bool logged(std::string_view needle) {
    for (const auto& value : diagnostics)
        if (value.find(needle) != std::string::npos) return true;
    return false;
}
Ms clockMs = 100000;
constexpr Party host{0x0186000000000101ULL, 0x0110000100000001ULL, 0x0110000100000001ULL};
constexpr Party member{host.hall, host.owner, host.owner + 1};
Party partyView = host;
Hunt sos{host.hall + 1, 1700000112, 66801};
bool onlineHall = true;
bool onlineQuest = false;
bool allow = true;
bool acceptJoin = true;
bool freshRoom = true;
bool failedRoom = false;
bool canSubscribe = true;
BYTE approvalState = 2;
int category = 3;
std::optional<Offer> broadcast;
Id roomRead{}, roomJoined{};
unsigned requests{}, joins{}, accepts{}, cancels{}, validators{};
unsigned finishCalls{};
bool autoSelection = true;
bool removeOnRecheck{};
bool rejectClearOnce{};
Address defaultSelection{}, defaultPrepare{};
using Callback = void (*)(void*, bool, BYTE);
void* who{};
Callback cb{};
bool acceptDuringDetach{};
std::string blob;
SaveStamp simulatedStamp{7000, 100000};

Seconds secondsNow() { return static_cast<Seconds>(clockMs / 1000); }
void step(Ms delta = 60) {
    clockMs += delta;
    if (broadcast && !partyView.isHost()) broadcast->pulse = secondsNow();
    update();
}
void menu(const char* name) {
    set(object, 0x14, 3u);
    set(object, 0x0C, 2u);
    auto table = base + 0x3218D08;
    auto getter = base + 0x10C58F0;
    auto dti = base + 0x4F8DC20;
    auto str = base + 0x3218CE0;
    set(object, 0, table);
    set(table, 0x20, getter);
    set(getter, 0, 0x05058D48u);
    set(getter, 3, static_cast<int>(dti - getter - 7));
    set<BYTE>(getter, 7, 0xC3);
    set(dti, 8, str);
    strcpy_s(reinterpret_cast<char*>(str), 80, name);
}
// Keep the full-size selection object clear of the packed 0x300-byte GUI
// rows, and use independent simulated type getters for the two quest panels.
void installQuestType(Address table, unsigned index, const char* name) {
    const auto getter = base + 0x150000 + index * 0x100;
    const auto dti = base + 0x3600000 + index * 0x100;
    const auto str = dti + 0x40;
    set(table, 0x20, getter);
    set(getter, 0, 0x05058D48u);
    set(getter, 3, static_cast<int>(dti - getter - 7));
    set<BYTE>(getter, 7, 0xC3);
    set(dti, 8, str);
    strcpy_s(reinterpret_cast<char*>(str), 80, name);
}
void appendQuestWindow(Address obj) {
    const auto rows = at<unsigned>(manager, 0x268);
    const auto list = at<Address>(manager, 0x278);
    REQUIRE(list == base + 0x9000 && rows < 256);
    set(list, rows * sizeof(Address), obj);
    set(manager, 0x268, rows + 1);
    if (at<unsigned>(manager, 0x26C) <= rows) set(manager, 0x26C, rows + 1);
}
void ensureSelection() {
    if (!autoSelection) return;
    const auto rows = at<unsigned>(manager, 0x268);
    const auto list = at<Address>(manager, 0x278);
    if (!list || !rows || rows > at<unsigned>(manager, 0x26C) || rows > 256) return;
    for (unsigned i = 0; i < rows; ++i) {
        const auto obj = at<Address>(list, i * sizeof(Address));
        if (obj && at<Address>(obj) == base + questSelectTable) return;
    }
    appendQuestWindow(defaultSelection);
}
void resetHunter() {
    set(q, 0x54, 0);
    set(q, 0x4C, -1);
    set(q, 0x12FF0, -1);
    set(q, 0xAE8C, -1);
    set(net, 0x53748, Id{});
    set(net, 0x53758, Id{});
    set<BYTE>(net, 0x5837A2, 0);
    set<BYTE>(net, 0x5837C9, 0);
    set<BYTE>(q, 0xAE3B, 0);
    approvalState = 2;
    set(net, 0x53388, -1);
    set(net, 0x583798, -1);
    set<BYTE>(net, 0x549D5, 0);
    onlineQuest = false;
    allow = acceptJoin = true;
    std::memset(reinterpret_cast<void*>(defaultSelection), 0, 0x126D0);
    set(defaultSelection, 0, base + questSelectTable);
    set(defaultSelection, 0x14, 0xBu);
    set(defaultSelection, 0x0C, 8u);
    set(defaultSelection, 0x35B0, -1);
    menu("uGUIHudItemBase");
}
// Exercise the production installation order across all 256 combinations.
// No PE header, signatures or call instructions exist in this fake image.
void interfaceMatrix() {
    constexpr std::array sites{mainBody, mainTick, sendText, joinResult, getRecord,
                               keyboardScan, departEntry, cancelEntry};
    for (unsigned bits = 0; bits < (1u << sites.size()); ++bits) {
        std::array<unsigned, sites.size()> attempts{};
        auto installed = [&](unsigned i) { return (bits & (1u << i)) != 0; };
        attachHooks([&](Address site) {
            for (unsigned i = 0; i < sites.size(); ++i) {
                if (sites[i] != site) continue;
                ++attempts[i];
                return installed(i);
            }
            REQUIRE(false);
            return false;
        });
        for (unsigned i = 0; i < sites.size(); ++i)
            REQUIRE(attempts[i] == (i == 1 && installed(0) ? 0u : 1u));
        REQUIRE(features.frames == (installed(0) || installed(1)));
        REQUIRE(features.commands == installed(2));
        REQUIRE(features.host == (features.frames && installed(3)));
        REQUIRE(features.follow == (features.frames && installed(4)));
        REQUIRE(features.keyboard == installed(5));
        REQUIRE(recoveryObservers == (features.follow && installed(3) && installed(6) && installed(7)));
    }
}

bool failNotice{}, failNoticeOnce{}, failCategoryOnce{}, failNameOnce{};
bool failSubscribeOnce{}, failAfterRequestOnce{}, failFinishOnce{}, failHall{};
void injectFault(bool& once) {
    if (!once) return;
    once = false;
    RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
}

void initialize() {
    base = reinterpret_cast<Address>(image.data());
    playerObject = base + 0xA000;
    entry = base + 0xB000;
    fields = base + 0xC000;
    definition = base + 0xD000;
    keyboard = base + 0x10000;
    object = base + 0x12000;
    defaultSelection = base + 0x60000;
    defaultPrepare = base + 0x80000;
    installQuestType(base + questSelectTable, 0, "uGUIQuestSelect");
    installQuestType(base + 0x3600400, 1, "uGUIQuestPrepare");
    set(defaultPrepare, 0, base + 0x3600400);
    set(defaultPrepare, 0x14, 0x1Bu);
    set(defaultPrepare, 0x0C, 8u);
    set(base, area, base + 0x40000);
    set(singleton(area), 0xD328, 306u);
    set(base, network, net);
    set(base, quest, q);
    set(base, gui, manager);
    set(base, chat, base + 0x8000);
    set(base, player, playerObject);
    set(playerObject, 0x50, playerObject);
    set(manager, 0x13FD0, object);
    set(manager, 0x268, 1u);
    set(manager, 0x26C, 1u);
    set(manager, 0x278, base + 0x9000);
    set(base, 0x9000, object);
    set(net, 0x54228, host.hall);
    set(net, 0x53890, 1u);
    set(net, 0x538A0, base + 0x9800);
    set(base, 0x9800, entry);
    set(entry, 0x10, fields);
    set(entry, 0x20, sos.room);
    set(fields, 0x110, sos.number);
    set(fields, 0x118, Id{1700000100});
    set(fields, 0x120, sos.started);
    set(definition, 0x30, sos.number);
    set<BYTE>(keyboard, 0x39, 27);
    resetHunter();
}
void fixture(unsigned used = 1, BYTE capacity = 4) {
    std::array<unsigned char, 255> b{};
    for (unsigned j = 0; j < used; ++j) {
        b[1 + 47 * j] = 'A';
        b[40 + 47 * j] = BYTE(j + 1);
    }
    for (int i = 0; i < 4; ++i) b[192 - i] = BYTE(sos.number >> (8 * i));
    for (int i = 0; i < 8; ++i) b[212 - i] = BYTE(sos.started >> (8 * i));
    b[204] = 1;
    b[249] = capacity;
    constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    blob.clear();
    for (std::size_t i = 0; i < 253; i += 3) {
        const unsigned triplet = b[i] * 65536 + b[i + 1] * 256 + b[i + 2];
        for (int shift : {18, 12, 6, 0}) blob += alphabet[(triplet >> shift) & 63];
    }
    blob.replace(blob.size() - 2, 2, "==");
}
void announce(unsigned used = 1) {
    ++sos.room;
    ++sos.started;
    broadcast = Offer{host.hall, host.owner, sos, secondsNow(), secondsNow()};
    fixture(used);
    step();
}
void dispatched(unsigned n) {
    REQUIRE(joins == n);
    REQUIRE(accepts == n);
    REQUIRE(roomJoined == sos.room);
    REQUIRE(requestPending());
    REQUIRE(cb != nullptr);
}
void showStablePanel() {
    const auto rows = at<unsigned>(manager, 0x268);
    const auto capacity = at<unsigned>(manager, 0x26C);
    const auto list = at<Address>(manager, 0x278);
    const auto next = at<Address>(list, rows * sizeof(Address));
    if (!observeQuestUi(manager).prepareActive()) appendQuestWindow(defaultPrepare);
    step();
    for (int i = 0; i < 3; ++i) step(100);
    set(list, rows * sizeof(Address), next);
    set(manager, 0x268, rows);
    set(manager, 0x26C, capacity);
}
void approvalReceived() {
    onlineQuest = true;
    set(net, 0x53748, sos.room);
    if (cb) cb(who, true, 0);
    step();
    set(net, 0x583798, 1);
    if (partyView.isHost() || approvalState != 2) step();
    else showStablePanel();
}
#include "live_replay.hpp"
#include "rejoin.hpp"

void observe() {
    set<Address>(manager, 0x13FD0, 0);
    step();
    REQUIRE(messages.empty());
    for (int i = 0; i < 6; ++i) step(1000);
    REQUIRE(messages.empty());
    set(manager, 0x13FD0, object);
    step();
    for (int i = 0; i < 3; ++i) step(1000);
    REQUIRE(messages.empty());
    set(manager, 0x13FD0, object + 0x300);
    step();
    for (int i = 0; i < 4; ++i) step(1000);
    REQUIRE(messages.empty());
    step(1000);
    REQUIRE(messages.size() == 1 && messages[0].find("/helpxdx off") != std::string::npos);
    REQUIRE(priority[0] && logged("startup notice submitted to local chat"));
    REQUIRE(messages[0].find(TOGETHER_VERSION) != std::string::npos);
    set<Address>(playerObject, 0x50, 0);
    step();
    set(playerObject, 0x50, playerObject);
    for (int i = 0; i < 7; ++i) step(1000);
    REQUIRE(messages.size() == 1);
    observeSelection(net, 1);
    step();
    REQUIRE(!broadcast);
    observeSelection(net, 0);
    set(q, 0x54, 1u);
    set(q, 0x4C, sos.number);
    set<BYTE>(net, 0x549D5, 1);
    step();
    REQUIRE(!broadcast);
    approvalReceived();
    REQUIRE(broadcast && broadcast->hunt == sos);
    command(Command::Off);
    step();
    REQUIRE(!broadcast && messages.back().find("/helpxdx on") != std::string::npos);
    command(Command::On);
    step();
    REQUIRE(!broadcast && messages.size() == 3);
    REQUIRE(priority[1] && priority[2]);
    resetHunter();
    partyView = member;
    step();
}
void follow() {
    menu("uGUIKitchen01");
    REQUIRE(menuState(manager) == Menu::Back);
    announce();
    REQUIRE(roomRead == sos.room);
    step(150);
    REQUIRE(joins == 0);
    keyboardUpdated(keyboard);
    REQUIRE(at<unsigned>(keyboard, 0x178) == (1u << 27));
    menu("uGUIEquipBox");
    REQUIRE(menuState(manager) == Menu::Back);
    step(280);
    REQUIRE(joins == 0);
    menu("uGUIHudItemBase");
    step(150);
    dispatched(1);
    const auto before = messages.size();
    approvalReceived();
    REQUIRE(messages.size() == before + 1);
    REQUIRE(messages.back() == "[helpxdx-together] 已跟随所长接取「黑龙」，请自行确认出发。");
    REQUIRE(!requestPending() && !cb);
    // A successful, still active quest prevents duplicate submissions.
    step();
    step(1000);
    REQUIRE(joins == 1 && currentNumber(q) == sos.number);
    broadcast.reset();
    resetHunter();
    // The 4/4 success and rejection paths run in fullAfterAttempt().
    set(q, 0x54, 1u);
    set(q, 0x4C, 1234u);
    announce();
    step(150);
    REQUIRE(joins == 1 && currentNumber(q) == 1234);
    broadcast.reset();
    resetHunter();
    step();
    REQUIRE(joins == 1);
    announce();
    broadcast.reset();
    step(150);
    REQUIRE(joins == 1);
    announce();
    partyView.owner += 3;
    step(150);
    REQUIRE(joins == 1);
    partyView = member;
    step();
    command(Command::Off);
    step();
    auto queryCount = requests;
    announce();
    step(200);
    REQUIRE(requests == queryCount && joins == 1);
    allow = false;
    command(Command::On);
    step();
    REQUIRE(requests == queryCount + 1);
    REQUIRE(joins == 1);
    step(200);
    REQUIRE(joins == 1 && messages.back().find("参加条件") != std::string::npos);
    REQUIRE(logged("native quest eligibility rejected code=0x000002C8 category=3"));
    allow = true;
    announce();
    acceptJoin = false;
    step(150);
    step();
    REQUIRE(joins == 2 && cancels == 1 && !requestPending());
    resetHunter();
    announce();
    step(150);
    dispatched(3);
    cb(who, false, 0);
    step();
    REQUIRE(cancels == 2 && !requestPending());
    resetHunter();
    announce();
    step(150);
    dispatched(4);
    resetHunter();
    step();
    REQUIRE(cancels == 2 && !requestPending());
    announce();
    blob[0] = '!';
    step(4000);
    REQUIRE(joins == 4);
    REQUIRE(validators >= 5);
}

void safeguards() {
    broadcast.reset();
    resetHunter();
    const auto baseJoins = joins;
    auto before = messages.size();
    command(Command::Off);
    command(Command::Off);
    command(Command::On);
    command(Command::On);
    step();
    REQUIRE(messages.size() == before + 4);
    REQUIRE(messages[before] == messages[before+1]);
    REQUIRE(messages[before+2] == messages[before+3]);
    for (auto where : {101u, 109u, 417u, 504u, 0u}) {
        set(singleton(area), 0xD328, where);
        REQUIRE(!idle(net, q));
    }
    for (auto where : {301u, 302u, 303u, 305u, 306u}) {
        set(singleton(area), 0xD328, where);
        REQUIRE(idle(net, q));
    }
    set(q, 0xAE8C, 40101u);
    REQUIRE(!idle(net, q));
    resetHunter();
    announce();
    set(q, 0x4C, 56789u);
    set(q, 0x54, 1u);
    step(180);
    REQUIRE(currentNumber(q) == 56789 && joins == baseJoins);
    broadcast.reset();
    resetHunter();
    step();
    REQUIRE(joins == baseJoins);

    menu("uGUICommonSaveLoad");
    announce();
    step(150);
    REQUIRE(menuState(manager) == Menu::Wait);
    menu("uGUIQuestPrepare");
    step(200);
    REQUIRE(menuState(manager) == Menu::Wait && joins == baseJoins);
    menu("uGUIKitchen00");
    step(220);
    set<unsigned>(keyboard, 0x178, 0);
    command(Command::Off);
    keyboardUpdated(keyboard);
    REQUIRE(at<unsigned>(keyboard, 0x178) == 0);
    step();
    broadcast.reset();
    command(Command::On);
    step();
    resetHunter();
    step();
    REQUIRE(joins == baseJoins);

    freshRoom = false;
    auto issued = requests;
    announce();
    step(930);
    step(930);
    step(1600);
    REQUIRE(joins == baseJoins && requests == issued + 3);
    REQUIRE(messages.back().find("[HX203]") != std::string::npos && messages.back().find("超时") != std::string::npos);
    freshRoom = true;
    announce();
    canSubscribe = false;
    step(150);
    step();
    REQUIRE(joins == baseJoins && !requestPending() && !cb);
    canSubscribe = true;
    announce();
    step(150);
    dispatched(baseJoins + 1);
    before = messages.size();
    approvalState = 1;
    approvalReceived();
    REQUIRE(requestPending() && messages.size() == before);
    approvalState = 2;
    showStablePanel();
    REQUIRE(!requestPending() && messages.size() == before + 1);
    REQUIRE(messages.back().find("自行确认出发") != std::string::npos);
    resetHunter();

    const auto aborted = cancels;
    announce();
    step(150);
    onlineQuest = true;
    set(net, 0x53748, sos.room + 2);
    step();
    REQUIRE(!requestPending() && cancels == aborted);
    resetHunter();
    announce();
    step(150);
    step(15001);
    REQUIRE(requestPending() && cancels == aborted);
    step(15000);
    REQUIRE(requestPending() && joinDelayed() && cancels == aborted);
    broadcast.reset();
    resetHunter();
    step();
    REQUIRE(!requestPending() && !cb);
    announce();
    step(150);
    fixture(4);
    REQUIRE(requestPending() && cb);
    cb(who, false, 0);
    step();
    REQUIRE(!requestPending() && messages.back().find("人数已满") != std::string::npos);
    resetHunter();
}

void waitDiagnostics() {
    resetHunter();
    auto oldJoins = joins;
    auto oldRequests = requests;
    diagnostics.clear();
    menu("uGUIQuestPrepare");
    set(object, 0x14, 0u);
    set(object, 0x0C, 0u);
    REQUIRE(menuState(manager) == Menu::None);
    announce(2);
    step(1600);
    dispatched(++oldJoins);
    REQUIRE(requests == oldRequests + 1);
    REQUIRE(logged("room matched") && logged("ready to submit"));
    approvalReceived();
    resetHunter();
    diagnostics.clear();
    oldRequests = requests;
    menu("uGUICommonSaveLoad");
    set(object, 0x14, 0u);
    REQUIRE(menuState(manager) == Menu::Wait);
    announce(2);
    for (int i = 0; i < 100; ++i) step(100);
    REQUIRE(logged("waiting for window uGUICommonSaveLoad") && logged("local check timeout"));
    REQUIRE(requests == oldRequests + 1 && joins == oldJoins);
    resetHunter();
    diagnostics.clear();
    oldRequests = requests;
    menu("uGUIStartMenu");
    announce(2);
    for (int i = 0; i < 30; ++i) step(100);
    REQUIRE(requests == oldRequests + 1 && joins == oldJoins);
    REQUIRE(logged("closing menu uGUIStartMenu"));
    set(object, 0x14, 0u);
    set(object, 0x0C, 0u);
    step(100);
    REQUIRE(requests == oldRequests + 2 && joins == oldJoins && logged("refreshing after wait"));
    freshRoom = false;
    step(100);
    REQUIRE(joins == oldJoins && logged("waiting for room callback"));
    freshRoom = true;
    fixture(4);
    step(100);
    dispatched(++oldJoins);
    REQUIRE(!logged("result=full"));
    approvalReceived();
    REQUIRE(logged("result=standby"));
    resetHunter();
    diagnostics.clear();
    menu("uGUIEquipBox");
    announce(2);
    for (int i = 0; i < 18; ++i) step(100);
    menu("uGUIHudItemBase");
    step(100);
    REQUIRE(joins == oldJoins);
    step(100);
    dispatched(++oldJoins);
    REQUIRE(logged("room refreshed"));
    approvalReceived();
    resetHunter();
    diagnostics.clear();
    announce(2);
    blob[0] = '!';
    for (int i = 0; i < 34; ++i) step(100);
    REQUIRE(joins == oldJoins && logged("invalid BinaryData"));
    REQUIRE(messages.back().find("[HX207]") != std::string::npos && messages.back().find("解码") != std::string::npos);
    diagnostics.clear();
    announce(2);
    broadcast.reset();
    step(100);
    REQUIRE(joins == oldJoins && logged("leader message missing"));
}

void inactiveMenus() {
    partyView = member;
    step();
    for (const char* type : {"uGUIStartMenu", "uGUIKitchen01", "uGUIEquipBox"}) {
        resetHunter();
        diagnostics.clear();
        menu(type);
        const auto before = joins;
        announce(2);
        step(100);
        REQUIRE(joins == before);
        set<unsigned>(keyboard, 0x178, 0);
        keyboardUpdated(keyboard);
        REQUIRE(at<unsigned>(keyboard, 0x178) == (1u << 27));
        // The UI stopped moving and drawing, but the same object and UnitParam remain.
        set(object, 0x14, 0u);
        unsigned extraBacks{};
        for (unsigned i = 0; i < 100 && joins == before; ++i) {
            set<unsigned>(keyboard, 0x178, 0);
            step(100);
            keyboardUpdated(keyboard);
            if (at<unsigned>(keyboard, 0x178)) ++extraBacks;
        }
        std::printf("%s extra backs=%u joins=%u timeout=%d\n", type, extraBacks,
                    joins - before, logged("local check timeout"));
        REQUIRE(extraBacks == 0);
        REQUIRE(logged("elapsed_ms=200 queries=1 back_requests=1 back_pulses=1"));
        dispatched(before + 1);
        approvalReceived();
        REQUIRE(!requestPending());
    }
    resetHunter();
    for (const char* type : {"uGUIQuestPrepare", "uGUICommonSaveLoad"}) {
        diagnostics.clear();
        menu(type);
        set(object, 0x14, 0u);
        REQUIRE(menuState(manager) == Menu::Wait);
        const auto before = joins;
        announce(2);
        for (unsigned i = 0; i < 100; ++i) {
            step(100);
            keyboardUpdated(keyboard);
            REQUIRE(at<unsigned>(keyboard, 0x178) == 0);
        }
        REQUIRE(joins == before && !requestPending());
        REQUIRE(logged("elapsed_ms=10000 queries=1 back_requests=0 back_pulses=0"));
    }
}

void residentWindow() {
    partyView = member;
    auto normalWindow = [] {
        menu("uGUICommonSaveLoad");
        set(object, 0x14, 0xBu);
        set(object, 0x0C, 8u);
        set(object, 8, 1u);
    };
    auto townWait = [] {
        for (unsigned i = 0; i < 60; ++i) step(100);
    };
    for (unsigned round = 1; round <= 2; ++round) {
        broadcast.reset();
        resetHunter();
        normalWindow();
        townWait();
        diagnostics.clear();
        auto start = clockMs;
        announce(2);
        freshRoom = false;
        step(100);
        freshRoom = true;
        for (int i = 0; i < 99 && joins < round; ++i) step(100);
        std::printf("B/8 round=%u ms=%llu joins=%u backs=%u timeout=%d\n", round,
                    static_cast<unsigned long long>(clockMs - start), joins, backPulseCount(),
                    logged("local check timeout"));
        REQUIRE(logged("room matched") && logged("eligibility passed"));
        REQUIRE(!logged("local check timeout") && backPulseCount() == 0);
        REQUIRE(logged("stable save UI observed before offer") && logged("native SOS join queued"));
        dispatched(round);
        approvalReceived();
        REQUIRE(!requestPending());
    }
}

void saveTransitions() {
    partyView = member;
    auto saveWindow = [] {
        menu("uGUICommonSaveLoad");
        set(object, 0x14, 0xBu);
        set(object, 0x0C, 8u);
        set(object, 8, 1u);
    };
    auto wait = [](unsigned frames) {
        for (unsigned i = 0; i < frames; ++i) {
            step(100);
            keyboardUpdated(keyboard);
        }
    };
    for (unsigned test = 0; test < 10; ++test) {
        resetHunter();
        broadcast.reset();
        observeMenus({}, 0, clockMs);
        diagnostics.clear();
        simulatedStamp = {7500, 100000};
        if (test != 0) saveWindow();
        if (test == 1) simulatedStamp = {};
        wait(test == 2 ? 12 : 40);
        if (test == 0) saveWindow();
        if (test == 3) step(1200);
        announce(2);
        if (test == 4) ++simulatedStamp.modified;
        if (test == 5) ++simulatedStamp.size;
        if (test == 6) set(object, 8, 2u);
        if (test == 7) set(object, 0x14, 3u);
        if (test == 8) menu("uGUIQuestPrepare");
        if (test == 9) set(manager, 0x13FD0, object + 0x50);
        wait(2);
        if (test == 6) set(object, 8, 1u); // Cannot restore trust mid-offer.
        wait(98);
        REQUIRE(joins == 0 && accepts == 0 && backPulseCount() == 0);
        REQUIRE(logged("local check timeout"));
        if (test < 4) REQUIRE(logged("no stable save UI before offer"));
        else if (test != 8) REQUIRE(logged("save state changed"));
        if (test == 1) REQUIRE(logged("save metadata unavailable"));
        if (test == 4 || test == 5) REQUIRE(logged("save metadata changed"));
        set(manager, 0x13FD0, object);
    }
    // A stable resident must never hide a second protected window.
    broadcast.reset();
    saveWindow();
    wait(50);
    auto baseline = residentBeforeOffer();
    REQUIRE(baseline.window == object);
    const auto second = object + 0x300;
    set(base, 0x9008, second);
    set(manager, 0x268, 2u);
    set(manager, 0x26C, 2u);
    const auto table = base + 0x3219D08;
    const auto getter = base + 0x10C68F0;
    const auto dti = base + 0x4F8EC20;
    const auto str = base + 0x3219CE0;
    set(second, 0, table);
    set(second, 0x14, 3u);
    set(table, 0x20, getter);
    set(getter, 0, 0x05058D48u);
    set(getter, 3, static_cast<int>(dti - getter - 7));
    set<BYTE>(getter, 7, 0xC3);
    set(dti, 8, str);
    for (const char* name : {"uGUIQuestPrepare", "uGUICommonSaveLoad"}) {
        strcpy_s(reinterpret_cast<char*>(str), 80, name);
        REQUIRE(menuState(manager, nullptr, &baseline) == Menu::Wait);
    }
    strcpy_s(reinterpret_cast<char*>(str), 80, "uGUIKitchen01");
    MenuDetail back{};
    REQUIRE(menuState(manager, &back, &baseline) == Menu::Back);
    requestBack(baseline, back);
    ++simulatedStamp.modified;
    keyboardUpdated(keyboard);
    REQUIRE(backPulseCount() == 0);
    REQUIRE(menuState(manager, nullptr, &baseline) == Menu::Wait);
}

void reducedInterfaces() {
    attachHooks([](Address site) { return site != keyboardScan; });
    REQUIRE(!features.keyboard && features.follow && features.host);
    failNameOnce = true;
    partyView = member;
    step();
    menu("uGUIKitchen01");
    announce(2);
    for (int i = 0; i < 5; ++i) {
        step(100);
        keyboardUpdated(keyboard);
    }
    REQUIRE(logged("waiting for manual close") && backPulseCount() == 0 && joins == 0);
    menu("uGUIHudItemBase");
    step(100);
    dispatched(1);
    approvalReceived();
    REQUIRE(messages.back() == "[helpxdx-together] 已跟随所长接取救援任务，请自行确认出发。");
    REQUIRE(!failNameOnce && logged("quest name fault"));
    resetHunter();
    category = 3;
    menu("uGUICommonSaveLoad");
    announce(2);
    for (int i = 0; i < 100; ++i) step(100);
    REQUIRE(backPulseCount() == 0 && joins == 1 && logged("local check timeout"));
    resetHunter();
    announce(2);
    step(100);
    dispatched(2);
    approvalReceived();
}

void diagnosticFlow() {
    auto count = [](std::string_view token) {
        unsigned n = 0;
        for (const auto& line : diagnostics) n += line.find(token) != std::string::npos;
        return n;
    };
    // Replay an identical event as leader and follower, with no borrowed local index.
    step();
    observeSelection(net, 0);
    set(q, 0x54, 1u);
    set(q, 0x4C, sos.number);
    set<BYTE>(net, 0x549D5, 1);
    step();
    step(2100);
    approvalReceived();
    REQUIRE(broadcast && logged("host waiting for standby"));
    REQUIRE(logged("host published SOS selection_to_publish_ms=2220"));
    const auto offer = *broadcast;
    auto again = offer;
    ++again.pulse;
    REQUIRE(huntLabel(offer.hunt) == huntLabel(again.hunt));
    ++again.hunt.started;
    REQUIRE(huntLabel(offer.hunt) != huntLabel(again.hunt));
    char tag[64]{};
    std::snprintf(tag, sizeof(tag), "sos=%08X quest=%u ", huntLabel(sos), sos.number);
    REQUIRE(logged(std::string(tag) + "host published SOS"));
    command(Command::Off);
    step();
    REQUIRE(logged("host stopped reason=disabled"));
    command(Command::On);
    step();
    resetHunter();
    partyView = member;
    step();
    fixture(2);
    broadcast = offer;
    step();
    freshRoom = false;
    step(100);
    freshRoom = true;
    step(150);
    dispatched(1);
    approvalReceived();
    REQUIRE(logged(std::string(tag) + "follower received SOS valid=1 idle=1"));
    REQUIRE(logged("Steam room callback observed attempt=1 wait_ms=250"));
    REQUIRE(logged("room members=2 capacity=4"));
    REQUIRE(logged("native join callback accepted=1 code=0"));
    REQUIRE(logged("native standby confirmed"));
    REQUIRE(logged(std::string(tag) + "follow outcome (0x00000008) result=standby total_ms=670"));
    for (const auto& line : diagnostics) {
        for (auto id : {member.me, member.owner, member.hall, sos.room, sos.started}) {
            REQUIRE(line.find(std::to_string(id)) == std::string::npos);
            char raw[32]{};
            std::snprintf(raw, sizeof(raw), "%016llX", static_cast<unsigned long long>(id));
            REQUIRE(line.find(raw) == std::string::npos);
        }
        REQUIRE(line.find(blob) == std::string::npos && line.find("SAVEDATA1000") == std::string::npos);
        REQUIRE(line.size() < 511);
        std::puts(line.c_str());
    }
    diagnostics.clear();
    resetHunter();
    announce(2);
    step(100);
    dispatched(2);
    cb(who, false, 255);
    step(100);
    REQUIRE(count("native join callback accepted=0 code=255") == 1);
    REQUIRE(logged("native SOS join rejected reason=callback"));
    REQUIRE(logged("result=join_failed"));
    diagnostics.clear();
    resetHunter();
    announce(4);
    step(100);
    dispatched(3);
    REQUIRE(logged("room members=4 capacity=4") && !logged("result=full"));
    cb(who, false, 0);
    step();
    REQUIRE(logged("result=full") && logged("post-join failure same_room=1 members=4 capacity=4 full=1"));
    set(q, 0x54, 1u);
    announce(2);
    REQUIRE(logged("hunter busy area=306 quest_state=1") && logged("result=busy total_ms=0"));
    resetHunter();
    freshRoom = false;
    failedRoom = true;
    announce(2);
    for (int i = 0; i < 40; ++i) step(100);
    REQUIRE(logged("room callback failed") && logged("result=unavailable"));
    REQUIRE(count("Steam room query attempt=") == 4);
    freshRoom = true;
    failedRoom = false;
    diagnostics.clear();
    menu("uGUICommonSaveLoad");
    announce(2);
    for (int i = 0; i < 200; ++i) step(50);
    REQUIRE(count("SOS waiting elapsed_ms=") == 4);
    REQUIRE(count("follower received SOS") == 1 && count("menu snapshot") == 6 && diagnostics.size() < 42);
    REQUIRE(logged("result=expired total_ms=10000") && joins == 3);
    diagnostics.clear();
    resetHunter();
    announce(2);
    step(100);
    dispatched(4);
    for (int i = 0; i < 300; ++i) step(50);
    REQUIRE(count("native join waiting") == 8);
    REQUIRE(requestPending() && !logged("native SOS status timed out"));
    step(15000);
    REQUIRE(logged("native SOS status timed out") && logged("result=join_delayed"));
}

void fullAfterAttempt() {
    partyView = member;
    step();
    // Stale 4/4 must never block the request, even on the last read.
    announce(4);
    step(100);
    dispatched(1);
    approvalReceived();
    REQUIRE(logged("result=standby") && !logged("result=full"));
    resetHunter();
    diagnostics.clear();
    announce(4);
    acceptJoin = false;
    step(100);
    REQUIRE(joins == 2 && !requestPending() && !cb && !logged("result=full"));
    step();
    REQUIRE(logged("result=full") && cancels == 1);
    resetHunter();
    diagnostics.clear();
    announce(4);
    step(100);
    dispatched(3);
    fixture(2);
    cb(who, false, 0);
    step();
    REQUIRE(logged("result=join_failed") && !logged("result=full"));
    resetHunter();
    diagnostics.clear();
    announce(4);
    step(100);
    dispatched(4);
    ++sos.started;
    fixture(4);
    cb(who, false, 0);
    step();
    REQUIRE(logged("same_room=0") && logged("result=join_failed") && !logged("result=full"));
    resetHunter();
    diagnostics.clear();
    canSubscribe = false;
    announce(4);
    step(100);
    step();
    REQUIRE(joins == 4 && logged("result=join_failed") && !logged("post-join failure"));
    canSubscribe = true;
    resetHunter();
    diagnostics.clear();
    announce(4);
    step(100);
    dispatched(5);
    cb(who, false, 0);
    step();
    REQUIRE(logged("result=full") && !requestPending() && !cb);
    resetHunter();
    diagnostics.clear();
    announce(4);
    step(100);
    dispatched(6);
    ++cancelEvents;
    step();
    REQUIRE(logged("code=HX508") && !logged("result=full"));
}

void transientChecks() {
    partyView = member;
    step();
    unsigned success = 0;
    for (int state : {2, 1, 0, 10, -1}) {
        resetHunter();
        set(singleton(area), 0xD328, success % 2 ? 302u : 301u);
        diagnostics.clear();
        const auto sent = requests;
        set(net, 0x53388, state);
        set<BYTE>(q, 0xAE3B, 1);
        announce(2);
        REQUIRE(requests == sent + 1 && logged("reason=clear net_advisory=1"));
        step(100);
        dispatched(++success);
        approvalReceived();
        REQUIRE(logged("result=standby"));
        broadcast.reset();
        resetHunter();
        for (int i = 0; i < 5; ++i) step(100);
        REQUIRE(joins == success);
    }
    diagnostics.clear();
    set(net, 0x53388, 2);
    announce();
    broadcast.reset();
    step(100);
    REQUIRE(logged("leader message missing") && joins == success);
    set<BYTE>(q, 0xAE3B, 1);
    announce();
    set(q, 0x54, 1);
    set(q, 0x4C, 9999);
    step(200);
    REQUIRE(logged("reason=existing_quest") && currentNumber(q) == 9999);
    broadcast.reset();
    resetHunter();
    step();
    REQUIRE(joins == success);
    // Actual quest ownership still cancels a queued Back pulse.
    menu("uGUIStartMenu");
    announce();
    step(100);
    onlineQuest = true;
    step(60);
    keyboardUpdated(keyboard);
    REQUIRE(backPulseCount() == 0);
    resetHunter();
    step(100);
    REQUIRE(joins == success);
}

void changingState() {
    partyView = member;
    step();
    set(net, 0x53388, 1);
    announce(1);
    for (int i = 0; i < 20; ++i) {
        set(net, 0x53388, (i % 2) ? 1 : -1);
        step(50);
    }
    REQUIRE(requests == 1 && joins == 1 && !logged("local check timeout"));
    approvalReceived();
    REQUIRE(logged("result=standby"));
    resetHunter();
    broadcast.reset();
    diagnostics.clear();
    menu("uGUICommonSaveLoad");
    set(object, 0x14, 0xBu);
    set(object, 0x0C, 8u);
    set(object, 8, 0u);
    for (int i = 0; i < 45; ++i) step(100);
    set<BYTE>(q, 0xAE3B, 1);
    announce(1);
    const auto before = requests;
    REQUIRE(logged("accepted=1") && logged("quest_flag=1"));
    set(object, 8, 1u);
    step(120);
    set(object, 8, 0u);
    set<BYTE>(q, 0xAE3B, 0);
    for (int i = 0; i < 100; ++i) step(100);
    REQUIRE(logged("save state changed") && logged("save_changed=1"));
    REQUIRE(requests == before && joins == 1 && !backPulseCount());
}

void statusTime() {
    step();
    diagnostics.clear();
    command(parseCommand(" /helpxdx status "));
    REQUIRE(diagnostics.size() == 1 && messages.empty());
    const auto& receipt = diagnostics.front();
    const std::string prefix = "status command=\"/helpxdx status\" id=1 version=" TOGETHER_VERSION " received_local=";
    REQUIRE(receipt.starts_with(prefix));
    const auto stamp = receipt.substr(prefix.size());
    REQUIRE(stamp.size() == 23);
    const std::string pattern = "0000-00-00T00:00:00.000";
    for (unsigned i = 0; i < stamp.size(); ++i)
        REQUIRE(pattern[i] == '0' ? (stamp[i] >= '0' && stamp[i] <= '9') : stamp[i] == pattern[i]);
    step(160);
    REQUIRE(logged("id=1 version=" TOGETHER_VERSION " delay_ms=160 reason=clear"));
    REQUIRE(messages.size() == 1 && messages.back().find(TOGETHER_VERSION) != std::string::npos);
    REQUIRE(messages.back().ends_with("。"));
    partyView = member;
    step();
    command(Command::Off);
    command(Command::Status);
    command(Command::Status);
    step(60);
    REQUIRE(logged("manual status enabled=0 role=follower"));
    REQUIRE(logged("menu=clear id=2 version=" TOGETHER_VERSION " delay_ms=60"));
    REQUIRE(logged("menu=clear id=3 version=" TOGETHER_VERSION " delay_ms=60"));
    REQUIRE(messages.size() == 4 && messages.back().ends_with("。"));
    unsigned receipts{}, snapshots{};
    for (const auto& line : diagnostics) {
        if (line.find("received_local=") != std::string::npos) ++receipts;
        if (line.find("manual status") != std::string::npos) ++snapshots;
        if (line.find("received_local=") != std::string::npos ||
            line.find("manual status") != std::string::npos) std::puts(line.c_str());
    }
    REQUIRE(receipts == 3 && snapshots == 3 && !requests && !joins && !backPulseCount());
}

void selectedRowOnly() {
    partyView = member;
    step();
    set(q, 0x12FF0, 3);
    REQUIRE(idle(net, q));
    command(Command::Status);
    step();
    REQUIRE(logged("row_selected=1") && logged("reason=clear"));
    announce(1);
    step(100);
    dispatched(1);
    approvalReceived();
    REQUIRE(logged("result=standby"));
    resetHunter();
    set(q, 0x12FF0, 3);
    step(100);
    REQUIRE(joins == 1 && !requestPending());
    for (unsigned scenario = 0; scenario < 6; ++scenario) {
        resetHunter();
        set(q, 0x12FF0, 3);
        if (scenario == 0) set(q, 0x4C, 1234);
        if (scenario == 1) set(q, 0x54, 1);
        if (scenario == 2) set(q, 0xAE8C, 40101);
        if (scenario == 3) onlineQuest = true;
        if (scenario == 4) menu("uGUICommonSaveLoad");
        if (scenario == 5) menu("uGUIQuestPrepare");
        announce();
        for (int i = 0; i < 101; ++i) {
            step(100);
            keyboardUpdated(keyboard);
        }
        REQUIRE(joins == 1 && accepts == 1 && !backPulseCount() && !requestPending());
        if (!scenario) REQUIRE(currentNumber(q) == 1234);
    }
}

void statusCheck() {
    step();
    command(Command::Status);
    step();
    REQUIRE(messages.size() == 1 && messages.back().find("所长") != std::string::npos);
    REQUIRE(logged("manual status enabled=1 role=leader"));
    partyView = member;
    step();
    command(Command::Off);
    step();
    command(Command::Status);
    step();
    REQUIRE(messages.size() == 3 && messages.back().find("已关闭") != std::string::npos);
    REQUIRE(logged("manual status enabled=0 role=follower") && logged("menu snapshot"));
    announce();
    step(150);
    REQUIRE(requests == 0 && joins == 0 && !requestPending());
    command(Command::On);
    step();
    freshRoom = false;
    command(Command::Status);
    step(100);
    REQUIRE(logged("role=follower stage=inspecting") && joins == 0 && requests == 1);
    freshRoom = true;
    step(100);
    dispatched(1);
    approvalReceived();
    REQUIRE(logged("result=standby"));
}

void multiWindow() {
    partyView = member;
    step();
    menu("uGUICommonSaveLoad");
    auto registerSave = [](unsigned i, Address obj, unsigned flags, unsigned param) {
        set(base, 0x9000 + i * sizeof(Address), obj);
        set(obj, 0, at<Address>(object));
        set(obj, 8, 0u);
        set(obj, 0x14, flags);
        set(obj, 0x0C, param);
    };
    set(manager, 0x268, 4u);
    set(manager, 0x26C, 8u);
    registerSave(0, object, 0xBu, 8);
    registerSave(1, object, 0xBu, 8);
    registerSave(2, object + 0x300, 0xBu, 8);
    registerSave(3, object + 0x600, 0, 0);
    for (int i = 0; i < 40; ++i) step(100);
    const auto stable = residentBeforeOffer();
    REQUIRE(stable.window == object && stable.count == 2 && stable.rno == 0);
    set(base, 0x9000, object + 0x300);
    set(base, 0x9010, object);
    announce(1);
    step(281);
    dispatched(1);
    REQUIRE(logged("save_rows=4 resident_count=2 duplicates=1 prepare_rows=0 silent=1 reason=ok"));
    REQUIRE(logged("flags=B param=8 rno=0 state=resident"));
    REQUIRE(logged("accepted=1") && logged("room members=1 capacity=4"));
    approvalReceived();
    broadcast.reset();
    resetHunter();
    menu("uGUICommonSaveLoad");
    registerSave(1, object, 0xBu, 8);
    for (int i = 0; i < 40; ++i) step(100);
    announce(2);
    set(object + 0x300, 0x14, 3u);
    step(100);
    set(object + 0x300, 0x14, 0xBu);
    for (int i = 0; i < 99; ++i) step(100);
    REQUIRE(joins == 1 && logged("save state changed") && logged("local check timeout"));
    set(manager, 0x268, 5u);
    for (unsigned i = 0; i < 5; ++i) registerSave(i, object + i * 0x300, 0xBu, 8);
    for (int i = 0; i < 40; ++i) step(100);
    REQUIRE(!residentBeforeOffer().window);
    announce();
    step(200);
    REQUIRE(logged("reason=too_many_save_windows") && joins == 1 && backPulseCount() == 0);
}

// Simulate the two simultaneously registered objects from the 0.1.9 reports.
Address addWindow(unsigned slot, const char* type, unsigned flags = 0xBu, unsigned param = 8) {
    const auto obj = object + slot * 0x300;
    const auto table = base + 0x3218D08 + slot * 0x1000;
    const auto getter = base + 0x10C58F0 + slot * 0x1000;
    const auto dti = base + 0x4F8DC20 + slot * 0x1000;
    const auto str = base + 0x3218CE0 + slot * 0x1000;
    set(base, 0x9000 + slot * sizeof(Address), obj);
    set(obj, 0, table);
    set(obj, 8, 0u);
    set(obj, 0x0C, param);
    set(obj, 0x14, flags);
    set(table, 0x20, getter);
    set(getter, 0, 0x05058D48u);
    set(getter, 3, static_cast<int>(dti - getter - 7));
    set<BYTE>(getter, 7, 0xC3);
    set(dti, 8, str);
    strcpy_s(reinterpret_cast<char*>(str), 80, type);
    return obj;
}

Address idlePair() {
    partyView = member;
    resetHunter();
    broadcast.reset();
    observeMenus({}, 0, clockMs);
    diagnostics.clear();
    set(manager, 0x268, 190u);
    set(manager, 0x26C, 256u);
    std::memset(reinterpret_cast<void*>(base + 0x9000), 0, 190 * sizeof(Address));
    addWindow(0, "uGUICommonSaveLoad");
    return addWindow(1, "uGUIQuestPrepare");
}

#include "gui_checks.hpp"
#include "finish_checks.hpp"
#include "standby_guards.hpp"
#include "repeat_hunts.hpp"
#include "host_identity.hpp"
#include "network_replay.hpp"
#include "recovery.hpp"

void idlePrepare() {
    sos.number = 66845;
    set(definition, 0x30, sos.number);
    for (unsigned zone : {302u, 306u}) {
        const auto before = joins;
        set(singleton(area), 0xD328, zone);
        auto prepare = idlePair();
        REQUIRE(menuState(manager) == Menu::Wait);
        for (int i = 0; i < 50; ++i) step(100);
        const auto baseline = residentBeforeOffer();
        REQUIRE(baseline.window == object && menuState(manager, nullptr, &baseline) == Menu::None);
        command(Command::Status);
        step();
        REQUIRE(logged("stage=idle menu=clear") && logged("accepted=1"));
        REQUIRE(logged("uGUIQuestPrepare flags=B param=8 rno=0 state=idle_candidate"));
        REQUIRE(logged("prepare_candidate=1"));
        REQUIRE(messages.back().find("空闲") != std::string::npos);
        announce(1);
        freshRoom = false;
        step(50);
        freshRoom = true;
        step(200);
        REQUIRE(logged("room members=1 capacity=4") && logged("eligibility passed"));
        REQUIRE(logged("native SOS join queued") && !backPulseCount());
        dispatched(before + 1);
        set(prepare, 0x14, 0x1Bu);
        REQUIRE(menuState(manager, nullptr, &baseline) == Menu::Wait);
        approvalReceived();
        REQUIRE(logged("result=standby") && !requestPending());
        command(Command::Status);
        step();
        REQUIRE(messages.back().find("已有任务") != std::string::npos);
        REQUIRE(logged("uGUIQuestPrepare flags=1B param=8 rno=0 state=blocking"));
        announce(2);
        step(250);
        REQUIRE(joins == before + 1 && accepts == joins && !backPulseCount() && logged("result=busy"));
        std::printf("area=%u 190 rows, B/8/0 pair, 250 ms callback, one simulated standby, active 1B blocked\n", zone);
    }
}

void prepareTransitions() {
    auto wait = [](int frames) {
        for (int i = 0; i < frames; ++i) { step(100); keyboardUpdated(keyboard); }
    };
    unsigned submitted = 0;
    for (int i = 0; i < 18; ++i) {
        simulatedStamp = {7000, 100000};
        const auto prepare = idlePair();
        if (i == 0) set(prepare, 0x14, 0x1Bu);
        if (i == 1) set(prepare, 8, 1u);
        if (i == 2) set(prepare, 0x0C, 9u);
        if (i == 3) addWindow(2, "uGUIQuestPrepare");
        if (i == 4) simulatedStamp = {};
        if (i == 5 || i == 17) set<Address>(base, 0x9008, 0);
        // With no save window, an idle prepare row needs no observation time.
        if (i == 12 || i == 13) set<Address>(base, 0x9000, 0);
        wait(i == 6 ? 12 : (i == 12 || i == 13) ? 1 : 45);
        const auto baseline = residentBeforeOffer();
        if (i == 4 || i == 6 || i == 12 || i == 13) REQUIRE(!baseline.window);
        if (i == 3 || i == 5 || (i >= 7 && i <= 11) || i >= 14) REQUIRE(baseline.window == object);
        if (i == 5) set(base, 0x9008, prepare);
        freshRoom = false;
        announce(1);
        if (i == 7 || i == 13) set(prepare, 0x14, 0x1Bu);
        if (i == 8 || i == 15) set<Address>(base, 0x9008, 0);
        if (i == 9 || i == 16) {
            addWindow(2, "uGUIQuestPrepare");
            set<Address>(base, 0x9008, 0);
        }
        if (i == 10) ++simulatedStamp.modified;
        if (i == 11) set(prepare, 8, 1u);
        if (i == 14) addWindow(2, "uGUIQuestPrepare", 0x1Bu);
        if (i == 17) set(base, 0x9008, prepare);
        wait(2);
        REQUIRE(joins == submitted && !backPulseCount());
        // 8/9 restore the original set before the room callback. 15/16
        // keep the disappearance or replacement through submission.
        const bool background = i == 3 || i == 5 || i == 8 || i == 9 || i == 12 || i >= 15;
        if (i > 6 && i < 15) {
            set<Address>(base, 0x9010, 0);
            set(base, 0x9008, prepare);
            set(prepare, 8, 0u);
            set(prepare, 0x14, 0xBu);
            simulatedStamp = {7000, 100000};
        }
        freshRoom = true;
        if (background) {
            wait(1);
            dispatched(++submitted);
            approvalReceived();
            REQUIRE(logged("result=standby") && !requestPending());
            broadcast.reset();
            resetHunter();
            wait(4);
            REQUIRE(joins == submitted && accepts == submitted && !backPulseCount());
            continue;
        }
        wait(99);
        REQUIRE(joins == submitted && accepts == submitted && !backPulseCount() && !requestPending());
        if (i == 10) REQUIRE(logged("save_changed=1"));
        else if (i > 6) REQUIRE(logged("prepare_changed=1"));
        REQUIRE(logged("local check timeout"));
    }
    const auto prepare = idlePair();
    wait(45);
    addWindow(2, "uGUIEquipBox", 3, 2);
    announce(1);
    step(100);
    set(prepare, 0x14, 0x1Bu);
    keyboardUpdated(keyboard);
    wait(100);
    REQUIRE(!backPulseCount() && joins == submitted && logged("prepare state changed"));
    idlePair();
    wait(45);
    addWindow(2, "uGUIKitchen01", 3, 2);
    announce(1);
    step(100);
    set<Address>(base, 0x9010, 0);
    addWindow(3, "uGUIEquipBox", 3, 2);
    keyboardUpdated(keyboard);
    REQUIRE(!backPulseCount());
    wait(30);
    REQUIRE(backPulseCount() == 3 && logged("waiting for manual close"));
    REQUIRE(logged("closeable window uGUIKitchen01") && joins == submitted);
    set<Address>(base, 0x9018, 0);
    wait(3);
    dispatched(++submitted);
    REQUIRE(logged("room refreshed"));
    approvalReceived();
    wait(3);
    REQUIRE(joins == submitted && accepts == submitted && backPulseCount() == 3 && !requestPending());
}

void backgroundMenus() {
    auto advance = [](unsigned frames) {
        for (unsigned i = 0; i < frames; ++i) {
            step(100);
            keyboardUpdated(keyboard);
        }
    };
    auto populate = [&] {
        idlePair();
        // The first eight names and final row come from the 0.1.10 reports.
        // Fill the unreported rows with distinct synthetic menu and HUD objects.
        unsigned slot = 2;
        for (auto type : {"uGUIStartMenu", "uGUIItemMakeList", "uGUIItemPouch", "uGUIMenuOption",
                          "uGUIItemReplace", "uGUIRingMenu", "uGUIBoxItemReplace", "uGUIBoxItemSell"})
            addWindow(slot++, type);
        for (; slot < 42; ++slot) addWindow(slot, "uGUIEquipBox");
        addWindow(42, "uGUIEquipWeaponUpgradeEm117");
        for (slot = 43; slot < 190; ++slot) addWindow(slot, "uGUIHudItemBase");
        advance(50);
        REQUIRE(residentBeforeOffer().window == object);
    };
    sos.number = 1401;
    set(definition, 0x30, sos.number);
    for (unsigned zone : {302u, 306u}) {
        const auto before = joins;
        set(singleton(area), 0xD328, zone);
        populate();
        command(Command::Status);
        step();
        REQUIRE(logged("stage=idle menu=clear") && logged("rows=190 capacity=256"));
        REQUIRE(logged("closeable_rows=41 closeable_b8=41 background=41 active=0 uncertain=0"));
        REQUIRE(messages.back().find("空闲") != std::string::npos);
        announce(1);
        freshRoom = false;
        step(50);
        freshRoom = true;
        step(200);
        REQUIRE(logged("room members=1 capacity=4") && logged("wait_ms=250"));
        REQUIRE(logged("native submit checks passed") && logged("native selecting quest") &&
                logged("native selection confirmed") && logged("native room request returned queued=1"));
        dispatched(before + 1);
        approvalReceived();
        advance(5);
        REQUIRE(logged("result=standby") && !requestPending());
        REQUIRE(joins == before + 1 && accepts == joins && !backPulseCount());
        std::printf("area=%u quest=1401 menus=41 callback_ms=250 back_pulses=0 joins=1 simulated_standby=1\n", zone);
    }

    // The open menu is in the middle, with many idle rows following it.
    populate();
    const auto active = at<Address>(base, 0x9000 + 20 * sizeof(Address));
    set(active, 0x14, 0x1Bu);
    announce(2);
    const auto baseline = residentBeforeOffer();
    MenuDetail target{};
    REQUIRE(menuState(manager, &target, &baseline) == Menu::Back && target.object == active);
    REQUIRE(logged("background=40 active=1 uncertain=0"));
    REQUIRE(logged("closeable window uGUIEquipBox flags=1B param=8 rno=0 state=active"));
    advance(1);
    REQUIRE(joins == 2 && backPulseCount() == 1);
    set(active, 0x14, 0xBu);
    advance(3);
    dispatched(3);
    approvalReceived();
    REQUIRE(!requestPending() && backPulseCount() == 1);

    for (unsigned scenario = 0; scenario < 4; ++scenario) {
        populate();
        const auto before = joins;
        announce(2);
        if (scenario < 2) {
            // Add a B/8/0 menu, or replace one with a distinct instance of the
            // same type. Keep the replacement's vtable and row count unchanged.
            const auto other = object + 43 * 0x300;
            set(other, 0, at<Address>(active));
            if (scenario == 1) {
                set(base, 0x9000 + 20 * sizeof(Address), other);
                set<Address>(base, 0x9000 + 43 * sizeof(Address), 0);
            }
        } else {
            // Active save or standby must suppress even a genuine Back target.
            set(active, 0x14, 0x1Bu);
            set(scenario == 2 ? object : at<Address>(base, 0x9008), 0x14, 0x1Bu);
        }
        if (scenario < 2) {
            advance(1);
            dispatched(before + 1);
            approvalReceived();
            REQUIRE(logged("result=standby") && !requestPending());
            broadcast.reset();
            resetHunter();
            advance(5);
            REQUIRE(joins == before + 1 && accepts == joins && backPulseCount() == 1);
        } else {
            advance(101);
            REQUIRE(joins == before && accepts == before && !requestPending() && backPulseCount() == 1);
        }
    }
}

void menuIdentity() {
    auto advance = [](unsigned frames) {
        for (unsigned i = 0; i < frames; ++i) {
            step(100);
            keyboardUpdated(keyboard);
        }
    };
    idlePair();
    const auto first = addWindow(2, "uGUIStartMenu");
    const auto kitchen = addWindow(3, "uGUIKitchen01", 0x1Bu);
    set(base, 0x9020, first);  // A second registration of the first object.
    advance(20);
    set(base, 0x9010, kitchen);
    set(base, 0x9018, first);
    advance(21);
    auto baseline = residentBeforeOffer();
    REQUIRE(baseline.window == object);
    // Opening a menu before the offer must not interfere with sampling.
    announce(1);
    step(100);
    REQUIRE(!joins && logged("closing menu uGUIKitchen01"));
    set(kitchen, 0x14, 0xBu);
    keyboardUpdated(keyboard);
    REQUIRE(!backPulseCount()); // Returned to idle before input was delivered.
    advance(1);
    dispatched(1);
    approvalReceived();
    REQUIRE(!requestPending() && !backPulseCount());

    auto expectOnce = [&] {
        const auto expected = joins + 1;
        advance(1);
        dispatched(expected);
        approvalReceived();
        REQUIRE(logged("result=standby") && !requestPending());
        broadcast.reset();
        resetHunter();
        advance(5);
        REQUIRE(joins == expected && accepts == expected && !backPulseCount());
    };
    // Changed type, RNO and param are ordinary menu diagnostics. A save
    // window that has not yet been sampled for three seconds still blocks.
    for (unsigned scenario = 0; scenario < 5; ++scenario) {
        idlePair();
        addWindow(2, "uGUIStartMenu");
        addWindow(3, "uGUIKitchen01");
        if (scenario == 4) set<Address>(base, 0x9000, 0);
        advance(scenario >= 3 ? 10 : 45);
        announce(1);
        if (scenario == 0) set(first, 0, at<Address>(kitchen));
        if (scenario == 1) set(first, 8, 123u);
        if (scenario == 2) set(first, 0x0C, 4u);
        if (scenario == 3) {
            const auto before = joins;
            advance(102);
            REQUIRE(joins == before && accepts == before && !backPulseCount() && logged("local check timeout"));
            continue;
        }
        command(Command::Status);
        expectOnce();
        if (scenario == 1 || scenario == 2) REQUIRE(logged("state=advisory"));
    }
    idlePair();
    // Exceed the former 96-menu cap with 97 independent B/8/0 instances.
    for (unsigned i = 2; i < 99; ++i) addWindow(i, "uGUIEquipBox");
    advance(45);
    REQUIRE(residentBeforeOffer().window == object);
    announce(1);
    REQUIRE(logged("background=97 active=0 uncertain=0"));
    expectOnce();
}

void followerReplay() {
    // Reproduce the timing and occupancy of the last two follower observations.
    // Room data and approval are synthetic. No contact with a running game.
    struct Scenario { unsigned number, players, callbackMs; };
    for (auto run : {Scenario{66846, 1, 266}, Scenario{66845, 2, 235}}) {
        const auto before = joins;
        sos.number = run.number;
        set(definition, 0x30, run.number);
        set(singleton(area), 0xD328, 302u);
        idlePair();
        for (unsigned slot = 2; slot < 43; ++slot)
            addWindow(slot, slot == 42 ? "uGUIEquipWeaponUpgradeEm117" : "uGUIEquipBox");
        for (unsigned slot = 43; slot < 190; ++slot) addWindow(slot, "uGUIHudItemBase");
        // Rebuild a different inactive item every 300 ms. Save history must
        // continue to accumulate even when ordinary menu objects keep changing.
        for (unsigned i = 0; i < 18; ++i) {
            set(base, 0x9010, object + (i % 2 ? 2 : 3) * 0x300);
            set(base, 0x9008, object + (i % 2 ? 1 : 43) * 0x300);
            if (!i) set(object + 43 * 0x300, 0, at<Address>(object + 0x300));
            set<Address>(base, 0x9000 + 43 * sizeof(Address), 0);
            step(300);
        }
        command(Command::Status);
        step();
        REQUIRE(logged("role=follower stage=idle menu=clear") && logged("accepted=1"));
        REQUIRE(logged("background=41 active=0 uncertain=0"));
        announce(run.players);
        const auto started = clockMs;
        freshRoom = false;
        step(50);
        REQUIRE(!requestPending() && joins == before);
        freshRoom = true;
        step(run.callbackMs - 50);
        REQUIRE(clockMs - started == run.callbackMs);
        dispatched(before + 1);
        REQUIRE(logged("eligibility passed") && logged("native SOS join queued"));
        REQUIRE(!logged("closing menu") && !logged("waiting for window"));
        approvalReceived();
        REQUIRE(logged("result=standby"));
        broadcast.reset();
        resetHunter();
        for (unsigned i = 0; i < 20; ++i) step(100);
        REQUIRE(joins == before + 1 && accepts == joins && !requestPending() && !backPulseCount());
        std::printf("simulation quest=%u players=%u/4 callback_ms=%u joins=1 back_pulses=0 standby=1\n",
                    run.number, run.players, run.callbackMs);
    }
}

void roomIdentity() {
    auto cached = [](Hunt other) {
        const Hunt original = sos;
        sos = other;
        fixture(2);
        sos = original;
    };
    auto snapshot = [](const char* role, Hunt observed, const char* start) {
        char line[128]{};
        std::snprintf(line, sizeof(line), "%s room snapshot observed_sos=%08X start=%s",
                      role, huntLabel(observed), start);
        return logged(line);
    };
    auto count = [](std::string_view token) {
        unsigned n = 0;
        for (const auto& line : diagnostics) n += line.find(token) != std::string::npos;
        return n;
    };
    // A verified correction survives a later cache miss during standby.
    step();
    observeSelection(net, 0);
    set(q, 0x54, 1u);
    set(q, 0x4C, sos.number);
    set<BYTE>(net, 0x549D5, 1);
    fixture(2);
    approvalReceived();
    REQUIRE(broadcast && broadcast->hunt == sos && snapshot("host", sos, "match"));
    const auto original = *broadcast;
    auto other = sos;
    ++other.started;
    cached(other);
    step(5000);
    REQUIRE(broadcast && broadcast->hunt == other && broadcast->issued == original.issued && snapshot("host", other, "changed"));
    blob.clear();
    step(5000);
    REQUIRE(broadcast && broadcast->hunt == other && broadcast->issued == original.issued && logged("host room snapshot missing"));
    REQUIRE(requests == 0 && count("host room snapshot") == 3);
    resetHunter();
    step();
    REQUIRE(!broadcast);
    partyView = member;
    step();

    // Losing the start stamp after an eligibility check must invalidate both
    // a queued back key and the previous qualification for the identical row.
    diagnostics.clear();
    menu("uGUIStartMenu");
    announce(2);
    step(100);
    REQUIRE(validators == 1 && joins == 0 && logged("closing menu"));
    other = sos;
    ++other.started;
    cached(other);
    step(100);
    keyboardUpdated(keyboard);
    REQUIRE(backPulseCount() == 0 && snapshot("follower", other, "changed"));
    menu("uGUIHudItemBase");
    for (int i = 0; i < 32; ++i) step(100);
    REQUIRE(requests == 4 && validators == 1 && joins == 0 && accepts == 0);
    fixture(2);
    step(100);
    dispatched(1);
    REQUIRE(snapshot("follower", sos, "match") && validators == 3);
    REQUIRE(count("eligibility passed") == 2);
    approvalReceived();
    REQUIRE(logged("result=standby"));
    resetHunter();

    // Six bounded queries, with the last result retained for 1.5 seconds.
    diagnostics.clear();
    auto before = requests;
    announce();
    other = sos;
    ++other.started;
    cached(other);
    for (int i = 1; i <= 75; ++i) {
        step(100);
        const unsigned expected = 1u + (i >= 9) + (i >= 18) + (i >= 32) + (i >= 46) + (i >= 60);
        REQUIRE(requests == before + expected);
    }
    REQUIRE(logged("result=unavailable total_ms=7500") && count("follower room snapshot") == 6);
    fixture();
    step(100);
    REQUIRE(joins == 1 && validators == 3 && accepts == 1);

    // A different quest number never gets the extra start-time queries.
    diagnostics.clear();
    before = requests;
    announce();
    other = sos;
    ++other.number;
    cached(other);
    for (int i = 0; i < 40; ++i) step(100);
    REQUIRE(requests == before + 3 && logged("quest number changed"));
    REQUIRE(logged("result=unavailable total_ms=3300") && joins == 1 && validators == 3);

    diagnostics.clear();
    before = requests;
    announce();
    other = sos;
    other.started = 0;
    cached(other);
    step(100);
    REQUIRE(snapshot("follower", other, "zero"));
    broadcast.reset();
    fixture();
    for (int i = 0; i < 20; ++i) step(100);
    REQUIRE(logged("leader message missing") && requests == before + 1);
    REQUIRE(joins == 1 && accepts == 1 && validators == 3 && !requestPending());
}

void moreCategories() {
    for (auto example : {std::pair{2, 30017u}, {4, 40101u}, {9, 49101u}, {12, 10150u}}) {
        resetHunter();
        category = example.first;
        sos.number = example.second;
        set(definition, 0x30, category == 2 ? 30000u : sos.number);
        const auto oldJoins = joins;
        announce();
        step(150);
        dispatched(oldJoins + 1);
        REQUIRE(currentNumber(q) == sos.number);
        if (category == 9) REQUIRE(at<BYTE>(q, 0x2A384) == 3);
        approvalReceived();
        REQUIRE(!requestPending() && messages.back().find("自行确认出发") != std::string::npos);
    }
}
#include "compat_paths.hpp"
#include "transient_faults.hpp"
#include "selection_demo.hpp"

void interruptedJoin() {
    partyView = member;
    step();
    failSubscribeOnce = true;
    announce(2);
    step(150);
    step();
    REQUIRE(!failSubscribeOnce && logged("submit fault") && logged("pending=0") && logged("result=join_failed"));
    REQUIRE(!cb && !requestPending() && !accepts && !joins && !cancels && idle(net, q));
    for (unsigned i = 0; i < 5; ++i) step(100);
    REQUIRE(requests == 1);

    diagnostics.clear();
    failAfterRequestOnce = true;
    announce(2);
    step(150);
    dispatched(1);
    REQUIRE(!failAfterRequestOnce && logged("submit fault") && logged("pending=1"));
    approvalReceived();
    REQUIRE(logged("result=standby") && !requestPending() && !cb && !cancels && joins == 1);

    const auto panel = idlePair();
    for (unsigned i = 0; i < 45; ++i) step(100);
    announce(2);
    step(150);
    dispatched(2);
    onlineQuest = true;
    set(net, 0x53748, sos.room);
    set(net, 0x583798, 1);
    set(net, 0x53388, 10);
    cb(who, true, 1);
    failFinishOnce = true;
    const auto before = finishCalls;
    const auto saved = at<int>(defaultSelection, 0x366C);
    for (unsigned i = 0; i < 20; ++i) step(100);
    REQUIRE(!failFinishOnce && logged("standby transition fault") && finishCalls == before + 1);
    REQUIRE(at<int>(defaultSelection, 0x366C) == saved && !cancels && requestPending());
    set(panel, 0x14, 0x1Bu);
    for (unsigned i = 0; i < 5; ++i) step(100);
    REQUIRE(logged("result=standby") && !requestPending() && !cb && !cancels && joins == 2);
}

void localCommands() {
    step();
    const auto self = singleton(chat);
    REQUIRE(self && !handleChat(self + 1, "/helpxdx off"));
    REQUIRE(!handleChat(self, "not /helpxdx off"));
    REQUIRE(!handleChat(self, "/helpxdx off other"));
    REQUIRE(!handleChat(self, nullptr));
    REQUIRE(!handleChat(self, ("/helpxdx off" + std::string(80, ' ') + "other").c_str()));
    REQUIRE(handleChat(self, "/helpxdx status"));
    step();
    REQUIRE(messages.size() == 1 && logged("manual status enabled=1"));
    failHall = true;
    REQUIRE(handleChat(self, "/helpxdx status"));
    step();
    REQUIRE(logged("hall identity fault") && logged("manual status enabled=1 role=unconfirmed"));
    REQUIRE(handleChat(self, "/helpxdx off"));
    step();
    REQUIRE(messages.back().find("已关闭") != std::string::npos);
    failHall = false;
    REQUIRE(handleChat(self, "/helpxdx on"));
    step();
    REQUIRE(messages.back().find("已开启") != std::string::npos);
}
} // namespace

namespace together {
bool Steam::connect() noexcept { state_ = State::Ready; return true; }
Seconds Steam::now() const noexcept { return secondsNow(); }
Party Steam::party(Id hall) const noexcept { REQUIRE(hall == partyView.hall); return partyView; }
std::optional<Offer> Steam::read(const Party& party) const noexcept {
    REQUIRE(party == partyView && !party.isHost());
    return broadcast;
}
bool Steam::write(const Party& party, const Wire& wire) const noexcept {
    REQUIRE(party.isHost());
    if (!wire[0] && rejectClearOnce) {
        rejectClearOnce = false;
        return false;
    }
    broadcast = decode(wire.data());
    return true;
}
bool Steam::fresh(Id room) const noexcept {
    if (!freshRoom || room != roomRead) return false;
    ensureSelection();
    return true;
}
bool Steam::roomFailed(Id room) const noexcept { return failedRoom && room == roomRead; }
bool Steam::request(Id room) const noexcept { roomRead = room; ++requests; return true; }
void Steam::clearQuery() const noexcept { roomRead = 0; }
std::string_view Steam::field(Id room, const char* key) const noexcept {
    REQUIRE(room == roomRead || (partyView.isHost() && onlineQuest && room == at<Id>(net, 0x53748)));
    return !std::strcmp(key,"BinarySize") ? std::string_view("253") : std::string_view(blob);
}
}

namespace together::mhw {
Ms tickMs() noexcept { return clockMs; }
SaveStamp saveStamp(Id me) noexcept {
    REQUIRE(me == member.me);
    return simulatedStamp;
}
void log(const char* text, std::uint32_t) noexcept { diagnostics.emplace_back(text); }
Address simulatedFunction(Address rva) noexcept {
    if (!features.follow) REQUIRE(rva != canJoin && rva != questCategory && rva != accept &&
        rva != joinRoom && rva != onJoined && rva != abortRequest && rva != finishSelection);
#define ROUTE(key, ...) case key: return reinterpret_cast<Address>(+[] __VA_ARGS__)
    switch (rva) {
    ROUTE(online, (Address, unsigned i) {
        if (failHall) RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
        return i == 1 ? onlineHall : onlineQuest;
    });
    ROUTE(isLeader, (Address, unsigned i) { REQUIRE(i == 1); return partyView.isHost(); });
    ROUTE(localOwnsQuest, (Address) { return false; });
    ROUTE(approval, (Address) -> BYTE { return approvalState; });
    ROUTE(finishSelection, (Address ui) {
        REQUIRE(ui && at<Address>(ui) == base + questSelectTable);
        REQUIRE(at<int>(ui, 0x2918) == 1 && at<unsigned>(ui, 0x292C) == sos.number);
        REQUIRE(at<int>(ui, 0x2920) == category && at<int>(q, 0x131FC) != 1);
        const auto phase = at<int>(ui, 0x366C);
        REQUIRE(phase == 0 || phase == 2 || phase == 4);
        ++finishCalls;
        injectFault(failFinishOnce);
        set(ui, 0x366C, phase == 0 ? 2 : phase == 2 ? 4 : 5);
    });
    ROUTE(localMessage, (Address chatManager, const char* s, float delay, int target, bool important) {
        REQUIRE(chatManager == singleton(chat) && delay == 0.0f && target == -1 && important);
        if (failNotice) RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
        injectFault(failNoticeOnce);
        messages.emplace_back(s);
        priority.push_back(important);
    });
    ROUTE(questName, (Address, unsigned n, int) -> const char* { REQUIRE(n == sos.number); injectFault(failNameOnce); return "黑龙"; });
    ROUTE(questCategory, (unsigned, int flag) { REQUIRE(flag == 0); injectFault(failCategoryOnce); return category; });
    ROUTE(questRank, (unsigned) -> std::uint16_t { return 10; });
    ROUTE(getDefinition, (Address, unsigned n) {
        REQUIRE(n == at<unsigned>(definition, 0x30));
        return definition;
    });
    ROUTE(investigationInit, (Address data) { return data; });
    ROUTE(investigationFill, (Address ui, int idx, Address data) {
        REQUIRE(idx == 0 && validationRecord(ui, idx));
        set(data, 8, sos.number);
        return true;
    });
    ROUTE(investigationId, (unsigned number) { return int(number % 100); });
    ROUTE(investigationAccept, (Address addr, int id, void* data, bool) {
        ++accepts;
        REQUIRE(data && id == 17);
        set(addr, 0x54, 1u);
        set(addr, 0x4C, 30000 + id);
    });
    ROUTE(expeditionFill, (Address ui, int idx, Address out) {
        REQUIRE(idx == 0 && validationRecord(ui, idx));
        set<BYTE>(out, 0xC, 1);
        return true;
    });
    ROUTE(expeditionAssign, (Address dst, Address src) {
        REQUIRE(dst == q + 0x13150 && at<BYTE>(src, 0xC) == 1);
    });
    ROUTE(questMap, (unsigned) { return 101; });
    ROUTE(specialAccept, (Address addr, unsigned number) {
        ++accepts;
        REQUIRE(at<int>(addr, 0x4C) == -1);
        set(addr, 0x54, 1u);
        set(addr, 0xAE8C, number);
    });
    ROUTE(initRecord, (Address addr) { return addr; });
    ROUTE(unpackRecord, (Address addr, const QuestRecord* r) {
        set(addr, 0x110, r->number());
        set(addr, 0x120, r->start());
        set<BYTE>(addr, 0x17C, BYTE(r->capacity()));
    });
    ROUTE(canJoin, (Address ui, unsigned no, int index, Address def, Address inv, std::uint16_t, int) {
        ++validators;
        if (removeOnRecheck && validators == 2) set(manager, 0x268, 1u);
        REQUIRE(no == sos.number && index == 0);
        REQUIRE((category == 2) == (inv != 0));
        REQUIRE(def == ((category == 2 || category == 4 || category == 9) ? 0 : definition));
        REQUIRE(at<Id>(validationRecord(ui, index), 0x120) == sos.started);
        REQUIRE(validationRecord(ui, 1) == 0);
        REQUIRE(validationRecord(ui + 1, index) == 0);
        return allow ? 0 : 0x2c8;
    });
    ROUTE(accept, (Address addr, unsigned number, bool) {
        ++accepts;
        REQUIRE(!at<int>(addr, 0x54));
        set(addr, 0x54, 1u);
        set(addr, 0x4C, number);
    });
    ROUTE(onJoined, (Address, void* context, Callback done) {
        injectFault(failSubscribeOnce);
        if (!canSubscribe) return false;
        who = context;
        cb = done;
        return true;
    });
    ROUTE(removeCallback, (Address, void* context, Callback done) {
        REQUIRE(cb == done && who == context);
        if (acceptDuringDetach) {
            acceptDuringDetach = false;
            done(context, true, 1);
        }
        cb = nullptr;
        return true;
    });
    ROUTE(markRescue, (Address, bool flag) { set<BYTE>(net, 0x549D5, flag); });
    ROUTE(joinRoom, (Address, unsigned slot, Id room, bool fromSearch) {
        REQUIRE(slot == 0 && fromSearch && at<BYTE>(net, 0x549D5) == 1);
        ++joins;
        roomJoined = room;
        set(net, 0x53758, room);
        return acceptJoin;
    });
    ROUTE(afterRequest, (Address) { injectFault(failAfterRequestOnce); });
    ROUTE(abortRequest, (Address) { ++cancels; resetHunter(); });
    default: std::fprintf(stderr, "Unexpected native call %llx\n", rva); std::exit(1);
    }
#undef ROUTE
}
}

int main(int argc, char** argv) {
    recoveryObservers = true;
    if (argc == 2 && std::string_view(argv[1]) == "interfaces") { interfaceMatrix(); return 0; }
    initialize();
    if (argc == 2 && std::string_view(argv[1]).starts_with("rejoin-")) {
        REQUIRE(replayRejoin(std::string_view(argv[1]).substr(7)));
        return 0;
    }
    if (argc == 2 && liveReplay(argv[1])) return 0;
    if (argc == 2 && std::string_view(argv[1]) == "selection-demo") { selectionDemo(); return 0; }
    if (argc == 2 && std::string_view(argv[1]) == "selection-fallback") { selectionFallback(); return 0; }
    if (argc == 2 && std::string_view(argv[1]) == "selection-ambiguous") { ambiguousSelection(); return 0; }
    if (argc == 2 && std::string_view(argv[1]) == "interrupted") { interruptedJoin(); return 0; }
    if (argc == 2 && std::string_view(argv[1]) == "commands") { localCommands(); return 0; }
    if (argc == 2 && std::string_view(argv[1]).starts_with("fault-")) { transientFaults(argv[1]); return 0; }
    if (argc == 2 && std::string_view(argv[1]) == "no-frames") {
        attachHooks([](Address site) { return site != mainBody && site != mainTick; });
        REQUIRE(!features.frames && features.commands);
        command(Command::Status);
        REQUIRE(logged("received_local=") && logged("capabilities host=0 follow=0 commands=1"));
        REQUIRE(messages.size() == 1 && messages.front().find("主循环不可用") != std::string::npos);
        REQUIRE(!requests && !joins && !accepts && !cancels);
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]).starts_with("compat-")) { compatPaths(argv[1]); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "release-log") == 0) {
        partyView = member;
        idlePair();
        for (int i = 0; i < 60; ++i) step(100);
        REQUIRE(messages.size() == 1 && messages.front().find(TOGETHER_VERSION) != std::string::npos);
        command(Command::Status);
        step();
        REQUIRE(messages.back().ends_with("空闲。") && logged("received_local=") && logged("manual status"));
        announce();
        step(100);
        approvalReceived();
        REQUIRE(joins == 1 && logged("result=standby") && logged("follower received SOS"));
        REQUIRE(logged("quest UI") && logged("local state") && logged("SOS check") &&
                logged("native standby confirmed") && logged("Steam room callback observed"));
        for (const auto& line : diagnostics)
            REQUIRE(line.find(blob) == std::string::npos && line.find(std::to_string(member.me)) == std::string::npos);
        for (const auto& line : diagnostics) std::puts(line.c_str());
        return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "quest-windows") == 0) { questUiChecks(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "local-standby") == 0) { finishChecks(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "standby-guards") == 0) { standbyGuards(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "idle-prepare") == 0) { idlePrepare(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "background-menus") == 0) { backgroundMenus(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "menu-identity") == 0) { menuIdentity(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "prepare-transitions") == 0) { prepareTransitions(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "room-identity") == 0) { roomIdentity(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "host-identity") == 0) { hostIdentity(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "standby-stamp") == 0) { standbyStampReplay(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "late-stamp") == 0) { lateStampReplay(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "repeat-hunts") == 0) { repeatHunts(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "full-after-attempt") == 0) { fullAfterAttempt(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "network-replay") == 0) { networkReplay(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "join-recovery") == 0) { joinRecovery(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "delayed-guards") == 0) { delayedGuards(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "changing-state") == 0) { changingState(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "transient") == 0) { transientChecks(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "multi-window") == 0) { multiWindow(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "status") == 0) { statusCheck(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "status-time") == 0) { statusTime(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "selected-row") == 0) { selectedRowOnly(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "follower-replay") == 0) { followerReplay(); return 0; }
    if (argc == 2 && std::strcmp(argv[1], "diagnostics") == 0) {
        diagnosticFlow();
        return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "save-transitions") == 0) {
        saveTransitions();
        return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "resident") == 0) {
        residentWindow();
        return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "reduced") == 0) {
        reducedInterfaces();
        return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "inactive-menus") == 0) {
        inactiveMenus();
        return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "early-off") == 0) {
        step();
        step(500);
        command(Command::Off);
        step();
        for (int i = 0; i < 8; ++i) step(1000);
        REQUIRE(messages.size() == 1 && messages.front().find("已关闭") != std::string::npos);
        REQUIRE(logged("startup notice superseded by off command"));
        REQUIRE(!logged("startup notice submitted to local chat"));
        command(Command::On);
        step();
        REQUIRE(messages.size() == 2 && messages.back().find("已开启") != std::string::npos);
        REQUIRE(priority.front() && priority.back());
        return 0;
    }
    observe();
    follow();
    safeguards();
    waitDiagnostics();
    moreCategories();
    std::printf("Passed %u adapter checks, %u eligibility calls\n", checks, validators);
}
