#pragma once

// The simulated GUI can register a panel after the Steam room callback.
// A retry is allowed only while the same offer is live and no join has run.
void selectionDemo() {
    partyView = member;
    autoSelection = false;
    step();
    announce(2);
    step(350);
    REQUIRE(logged("selection screen unavailable reason=missing"));
    REQUIRE(!requestPending() && !cb && !accepts && !joins && !cancels);
    for (int i = 0; i < 18; ++i) step(100);
    REQUIRE(!accepts && !joins && !requestPending());
    appendQuestWindow(defaultSelection);
    appendQuestWindow(defaultSelection);
    step(100);
    REQUIRE(logged("selection screen recovered reason=ready"));
    REQUIRE(requests == 2 && !joins); // refresh data older than 1.5 seconds
    step(100);
    dispatched(1);
    approvalReceived();
    REQUIRE(logged("result=standby") && !requestPending() && !cb && !cancels);
    REQUIRE(logged("native join callback accepted=1 code=0") && logged("native room confirmed"));
    REQUIRE(logged("native standby confirmed") && logged("panel_stable_ms="));
    for (int i = 0; i < 8; ++i) step(100);
    REQUIRE(joins == 1 && accepts == 1);
    for (const auto& line : diagnostics) {
        if (line.find("selection screen") != std::string::npos ||
            line.find("native SOS join queued") != std::string::npos ||
            line.find("follow outcome") != std::string::npos)
            std::puts(line.c_str());
    }
}

void selectionFallback() {
    const auto panel = idlePair();
    for (int i = 0; i < 45; ++i) step(100);
    const auto table = base + questSelectTable;
    const auto getter = at<Address>(table, 0x20);
    REQUIRE(getter != 0);
    set<Address>(table, 0x20, 0);
    announce(2);
    step(100);
    dispatched(1);
    REQUIRE(logged("selection screen identified reason=native_table"));
    REQUIRE(observeQuestUi(manager).select.instances == 1);
    onlineQuest = true;
    set(net, 0x53748, sos.room);
    set(net, 0x583798, 1);
    set(net, 0x53388, 10);
    cb(who, true, 1);
    for (int i = 0; i < 10; ++i) step(100);
    REQUIRE(finishCalls == 3 && requestPending() && !logged("result=standby"));
    set(panel, 0x14, 0x1Bu);
    for (int i = 0; i < 5; ++i) step(100);
    REQUIRE(logged("result=standby") && !requestPending() && !cb);
    REQUIRE(!cancels && joins == 1 && accepts == 1);
    set(table, 0x20, getter);

    // Rebuilding the closed quest menu during approval must not leave a
    // valid accepted join pinned to a defunct screen. Never move a partially
    // completed transition to a different object or issue another join.
    for (const bool afterFirst : {false, true}) {
        const auto prepare = idlePair();
        for (int i = 0; i < 45; ++i) step(100);
        const auto count = joins;
        const auto calls = finishCalls;
        announce(2);
        step(100);
        dispatched(count + 1);
        onlineQuest = true;
        set(net, 0x53748, sos.room);
        set(net, 0x583798, 1);
        set(net, 0x53388, 10);
        cb(who, true, 1);
        step(100);
        if (afterFirst) {
            step(300);
            REQUIRE(finishCalls == calls + 1);
        }
        const auto previous = finishCalls;
        const auto replacement = base + 0xA0000;
        set(replacement, 0, table);
        set(replacement, 0x14, 0xBu);
        set(replacement, 0x0C, 8u);
        set(replacement, 0x292C, 345u);
        appendQuestWindow(replacement);
        step(400);
        REQUIRE(finishCalls == previous && !selectionScreen(manager));
        // Drop the old registration and keep the new instance in the list.
        set(at<Address>(manager, 0x278), 190 * sizeof(Address), Address{});
        REQUIRE(selectionScreen(manager) == replacement);
        set(replacement, 0x2980, Address{1});
        for (int i = 0; i < 6; ++i) step(100);
        REQUIRE(finishCalls == previous && !cancels);
        set(replacement, 0x2980, Address{});
        step(100);
        REQUIRE(finishCalls == previous);
        for (int i = 0; i < 9; ++i) step(100);
        REQUIRE(finishCalls == (afterFirst ? previous : calls + 3));
        REQUIRE(at<unsigned>(replacement, 0x292C) == 345u);
        REQUIRE(!logged("result=standby") && requestPending());
        set(prepare, 0x14, 0x1Bu);
        for (int i = 0; i < 5; ++i) step(100);
        REQUIRE(logged("result=standby") && !requestPending() && !cb);
        REQUIRE(!cancels && joins == count + 1 && accepts == count + 1);
    }
}

void ambiguousSelection() {
    partyView = member;
    autoSelection = false;
    step();
    appendQuestWindow(defaultSelection);
    const auto alternative = base + 0xA0000;
    set(alternative, 0, base + questSelectTable);
    set(alternative, 0x14, 0xBu);
    set(alternative, 0x0C, 8u);
    appendQuestWindow(alternative);
    announce(2);
    step(350);
    REQUIRE(logged("selection screen unavailable reason=multiple"));
    REQUIRE(!selectionScreen(manager) && !requestPending() && !joins && !accepts);
    broadcast.reset();
    step(100);
    set(manager, 0x268, 2u);
    step(100);
    REQUIRE(!joins && !accepts && !cancels);
    REQUIRE(logged("leader message missing"));
    const auto table = base + questSelectTable;
    installQuestType(table, 3, "uGUIQuestSelectExtra");
    REQUIRE(!selectionScreen(manager));
    REQUIRE(std::string_view(findSelection(manager).reason()) == "type_conflict");
    installQuestType(table, 0, "uGUIQuestSelect");
    set(defaultSelection, 0, base + 0x3600800);
    installQuestType(base + 0x3600800, 4, "uGUIQuestSelect");
    REQUIRE(!selectionScreen(manager));
    REQUIRE(std::string_view(findSelection(manager).reason()) == "table_mismatch");
    set(defaultSelection, 0, table);
    step(100);
    REQUIRE(!joins && !accepts && !cancels);
    announce(2);
    step(100);
    dispatched(1);
    approvalReceived();
    REQUIRE(!cb && !requestPending() && !cancels);
}
