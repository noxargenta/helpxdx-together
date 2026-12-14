#pragma once

void questUiChecks() {
    const auto prepare = idlePair();
    const auto priorJoins = joins, priorAccepts = accepts, priorPulses = backPulseCount();
    const auto list = at<Address>(manager, 0x278);
    auto row = [list](unsigned slot, Address value) { set(list, slot * sizeof(Address), value); };
    auto snapshotUi = [] { return observeQuestUi(manager); };
    const QuestUi invalid{};
    REQUIRE(observeQuestUi(0) == invalid && !invalid.prepareActive());
    set(manager, 0x268, 0u);
    REQUIRE(snapshotUi() == invalid);
    set(manager, 0x268, 257u);
    REQUIRE(snapshotUi() == invalid);
    set(manager, 0x26C, 4096u);
    set(manager, 0x268, 2049u);
    REQUIRE(snapshotUi() == invalid);
    set(manager, 0x26C, 256u);
    set(manager, 0x268, 190u);
    set<Address>(manager, 0x278, 0);
    REQUIRE(snapshotUi() == invalid);
    set(manager, 0x278, list);

    // A valid list without either quest window differs from an invalid list.
    row(1, 0);
    addWindow(9, "uGUIQuestSelectExtra", 0x1B);
    addWindow(10, "uGUIQuestPrepareExtra", 0x1B);
    const auto empty = snapshotUi();
    REQUIRE(empty.valid && !empty.prepareActive() && empty != invalid);
    REQUIRE(empty.prepare == QuestUi::Window{} && empty.select == QuestUi::Window{});

    const auto selection = addWindow(2, "uGUIQuestSelect", 0x1B);
    const auto selecting = snapshotUi();
    REQUIRE(!selecting.prepareActive() && !selecting.prepare.rows);
    REQUIRE(selecting.select.rows == 1 && selecting.select.instances == 1 && selecting.select.active == 1);
    row(1, prepare);
    const auto idle = snapshotUi();
    REQUIRE(idle.valid && !idle.prepareActive() && idle.prepare.rows == 1 && idle.prepare.instances == 1);
    REQUIRE(idle.prepare.flags == 0xB && idle.prepare.param == 8 && !idle.prepare.rno);
    REQUIRE(idle.select == selecting.select);

    // Silent and unfamiliar states remain visible for diagnostics. In
    // particular, matching the flags alone cannot prove standby.
    auto checkInactive = [&](unsigned flags, unsigned param, unsigned rno) {
        set(prepare, 0x14, flags);
        set(prepare, 0x0C, param);
        set(prepare, 8, rno);
        const auto ui = snapshotUi();
        REQUIRE(ui.valid && ui.prepare.instances == 1 && !ui.prepareActive() && !ui.prepare.active);
        REQUIRE(ui.prepare.flags == flags && ui.prepare.param == param && ui.prepare.rno == rno);
    };
    checkInactive(0, 0, 0);
    checkInactive(0x3B, 8, 0);
    checkInactive(0x1B, 9, 0);
    checkInactive(0x1B, 8, 1);
    set(prepare, 8, 0u);
    const auto ready = snapshotUi();
    REQUIRE(ready.prepareActive() && ready.prepare.active == 1 && ready.prepare.flags == 0x1B);
    REQUIRE(ready.prepare.param == 8 && !ready.prepare.rno && ready != idle);

    const auto otherPrepare = addWindow(3, "uGUIQuestPrepare");
    const auto otherSelection = addWindow(4, "uGUIQuestSelect", 0x3B);
    row(5, prepare);
    row(6, selection);
    const auto multiple = snapshotUi();
    REQUIRE(multiple.prepare.rows == 3 && multiple.prepare.instances == 2 && multiple.prepare.active == 1);
    REQUIRE(multiple.select.rows == 3 && multiple.select.instances == 2 && multiple.select.active == 1);
    REQUIRE(multiple.prepareActive() && multiple.prepare.flags == 0x1B && multiple.select.flags == 0x1B);
    row(1, otherPrepare);
    row(2, otherSelection);
    row(3, prepare);
    row(4, selection);
    REQUIRE(snapshotUi() == multiple);
    set(otherPrepare, 0x14, 0x1Bu);
    REQUIRE(snapshotUi().prepare.active == 2);
    set(otherPrepare, 0x14, 0xBu);
    set(prepare, 0x14, 0xBu);
    set(selection, 0x14, 0xBu);
    const auto closed = snapshotUi();
    REQUIRE(!closed.prepareActive() && !closed.select.active && closed.select.flags == 0x3B);
    REQUIRE(closed != multiple && multiple.prepareActive());
    REQUIRE(joins == priorJoins && accepts == priorAccepts && backPulseCount() == priorPulses);
    REQUIRE(diagnostics.empty());
    idlePair();
}
