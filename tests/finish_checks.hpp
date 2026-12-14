#pragma once

// Included inside tests/game.cpp's simulation namespace after idlePair().
void finishChecks() {
    sos.number = 66845;
    set(definition, 0x30, sos.number);
    set(singleton(area), 0xD328, 302u);
    const auto initialCancels = cancels;
    for (const bool showPanel : {true, false}) {
        const auto prepare = idlePair();
        const auto select = addWindow(3, "uGUIQuestSelect");
        set(select, 0, base + questSelectTable);
        set(select, 0x2980, Address{});
        set(select, 0x366C, 0);
        set(select, 0x28F0, 0);
        set(select, 0x35B0, -1);
        for (int i = 0; i < 55; ++i) step(100);
        const auto baseline = residentBeforeOffer();
        REQUIRE(baseline.window == object && baseline.party == member && baseline.stamp == simulatedStamp);
        REQUIRE(menuState(manager, nullptr, &baseline) == Menu::None);

        const auto expected = joins + 1;
        const auto calls = finishCalls;
        announce(2);
        REQUIRE(broadcast && broadcast->hunt == sos && roomRead == sos.room);
        freshRoom = false;
        step(100);
        freshRoom = true;
        step(244);
        dispatched(expected);
        REQUIRE(logged("wait_ms=344") && logged("eligibility passed"));
        REQUIRE(currentNumber(q) == sos.number && at<Id>(net, 0x53758) == sos.room);
        // Approval precedes both the callback and phase 1 in the supplied trace.
        const auto queued = clockMs;
        for (int i = 0; i < 46; ++i) step(100);
        onlineQuest = true;
        set(net, 0x53748, roomJoined);
        set(net, 0x53388, 10);
        approvalState = 2;
        step(166);
        REQUIRE(clockMs - queued == 4766 && requestPending() && cb);
        REQUIRE(!logged("result=standby") && at<Id>(net, 0x53748) == broadcast->hunt.room);
        for (int i = 0; i < 9; ++i) step(100);
        REQUIRE(requestPending() && cb);
        cb(who, true, 1);
        set(net, 0x583798, 1);
        step(100);
        REQUIRE(clockMs - queued == 5766 && logged("native join callback accepted=1 code=1"));
        REQUIRE(requestPending() && !logged("result=standby"));
        for (int i = 0; i < 30; ++i) {
            step(100);
            REQUIRE(requestPending() && !logged("result=standby"));
        }
        REQUIRE(finishCalls == calls + 3 && at<unsigned>(prepare, 0x14) == 0xBu);
        REQUIRE(cancels == initialCancels && joins == expected && accepts == expected);

        if (showPanel) {
            // The simulated UI routine changes internal state only. Supply the
            // visible panel separately and require a continuous 300 ms sample.
            set(prepare, 0x14, 0x1Bu);
            step(100);
            for (int i = 0; i < 2; ++i) {
                step(100);
                REQUIRE(requestPending() && !logged("result=standby"));
            }
            step(100);
            REQUIRE(!requestPending() && !cb && logged("result=standby"));
            REQUIRE(currentNumber(q) == sos.number && cancels == initialCancels);
            const auto sent = requests;
            resetHunter();
            addWindow(0, "uGUICommonSaveLoad");
            set(prepare, 0x14, 0xBu);
            for (int i = 0; i < 40; ++i) step(100);
            REQUIRE(broadcast && broadcast->valid(member, secondsNow()));
            REQUIRE(requests == sent && !requestPending() && cancels == initialCancels);
        } else {
            for (int i = 0; i < 210; ++i) step(100);
            REQUIRE(!logged("result=standby") && !requestPending() && !cb);
            REQUIRE(cancels == initialCancels && currentNumber(q) == sos.number);
            REQUIRE(onlineQuest && at<Id>(net, 0x53748) == sos.room);
            command(Command::Cancel);
            step();
            REQUIRE(cancels == initialCancels + 1 && !requestPending());
            REQUIRE(currentNumber(q) == 0xFFFFFFFFu && !onlineQuest);
        }
        REQUIRE(finishCalls == calls + 3 && joins == expected && accepts == expected);
        REQUIRE(backPulseCount() == 0);
    }
}
