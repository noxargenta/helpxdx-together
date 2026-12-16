#pragma once

// The follower received six broadcasts with net_state=2 and a registered
// 9/8/0 selection screen. Keep one player, hall, plugin and UI throughout.
void networkReplay() {
    const auto prepare = idlePair();
    appendQuestWindow(defaultSelection);
    const auto restoreLobby = [&] {
        resetHunter();
        addWindow(0, "uGUICommonSaveLoad");
        set(prepare, 0x14, 0xBu);
        set(net, 0x53388, 2);
        set(defaultSelection, 0x14, 9u);
        set(defaultSelection, 0x2914, 1u);
        set(defaultSelection, 0x2918, 1u);
        set(defaultSelection, 0x291C, 2u);
        set(defaultSelection, 0x2920, 3u);
        set(defaultSelection, 0x2298, 0x60500C2u);
        REQUIRE(!at<int>(defaultSelection, 0x28F0) && !at<int>(defaultSelection, 0x366C));
        REQUIRE(!at<Address>(defaultSelection, 0x2980));
    };
    restoreLobby();
    // Only the known, inactive real selection screen may be ignored.
    // A callback, active selection or visible menu remains a real blocker.
    for (int n = 0; n < 40; ++n) step(100);
    const auto baseline = residentBeforeOffer();
    REQUIRE(baseline.window && menuState(manager, nullptr, &baseline) == Menu::None);
    set(defaultSelection, 0x2980, Address{1});
    REQUIRE(menuState(manager, nullptr, &baseline) == Menu::Back);
    set(defaultSelection, 0x2980, Address{});
    set(defaultSelection, 0x28F0, 11);
    REQUIRE(menuState(manager, nullptr, &baseline) == Menu::Back);
    set(defaultSelection, 0x28F0, 0);
    set(defaultSelection, 0x366C, 2);
    REQUIRE(menuState(manager, nullptr, &baseline) == Menu::Back);
    set(defaultSelection, 0x366C, 0);
    set(defaultSelection, 0x14, 0x1Bu);
    REQUIRE(menuState(manager, nullptr, &baseline) == Menu::Back);
    set(defaultSelection, 0x14, 9u);
    const Hunt repeated{host.hall + 33, 1700000303, 61808};
    // Use a genuine reselection in rounds 3 and 4, with the same exact
    // room and start stamp and a new issue time following the clear.
    const std::array<Hunt, 6> hunts{{
        {host.hall + 31, 1700000301, 66845},
        {host.hall + 32, 1700000302, 66861},
        repeated, repeated,
        {host.hall + 35, 1700000305, 66841},
        {host.hall + 36, 1700000306, 607}
    }};
    Offer prior{};
    for (unsigned i = 0; i < hunts.size(); ++i) {
        set(singleton(area), 0xD328, i < 4 ? 302u : 306u);
        for (int n = 0; n < 40; ++n) step(100);
        REQUIRE(partyView == member && residentBeforeOffer().window == object);
        REQUIRE(at<int>(net, 0x53388) == 2 && selectionScreen(manager) == defaultSelection);
        REQUIRE(!requestPending() && !cb && !followHunt().valid());
        diagnostics.clear();
        sos = hunts[i];
        set(definition, 0x30, sos.number);
        fixture(i == 5 ? 2 : 1);
        broadcast = Offer{host.hall, host.owner, sos, secondsNow(), secondsNow()};
        if (i == 3) REQUIRE(prior.hunt == sos && prior.issued < broadcast->issued);
        prior = *broadcast;
        const auto previous = requests;
        step();
        REQUIRE(requests == previous + 1 && roomRead == sos.room);
        REQUIRE(logged("net_state=2 reason=clear net_advisory=1") && logged("selection window 9/8/0 state=background"));
        step(250);
        dispatched(i + 1);
        REQUIRE(currentNumber(q) == sos.number && !backPulseCount());

        onlineQuest = true;
        set(net, 0x53748, roomJoined);
        set(net, 0x583798, 1);
        cb(who, true, 1);
        for (int n = 0; n < 8; ++n) step(100);
        REQUIRE(requestPending() && finishCalls == (i + 1) * 3);
        set(prepare, 0x14, 0x1Bu);
        for (int n = 0; n < 4; ++n) step(100);
        REQUIRE(logged("result=standby") && !requestPending() && !cb);
        REQUIRE(currentNumber(q) == sos.number && at<Id>(net, 0x53748) == sos.room);

        // A still-broadcast SOS must start a fresh lookup after cancellation.
        // Keep the original guard against unstable save windows.
        ++cancelEvents;
        restoreLobby();
        for (int n = 0; n < 40; ++n) step(100);
        REQUIRE(broadcast && broadcast->sameEvent(prior) && broadcast->valid(member, secondsNow()));
        REQUIRE(!followHunt().valid() && !requestPending() && !cb);
        REQUIRE(requests == previous + 2 && joins == i + 1 && accepts == i + 1);
        REQUIRE(!cancels && !backPulseCount() && !onlineQuest);
        std::printf("round=%u quest=%u net_state=2 queries=2 joins=1 standby=1 duplicate_joins=0\n",
                    i + 1, sos.number);
        broadcast.reset();
        step(100);
    }
}
