#pragma once

void standbyGuards() {
    auto advance = [](int count) { while (count-- > 0) step(100); };
    auto begin = [&] {
        set(q, 0x131FC, 0u);
        const auto prepare = idlePair();
        advance(45);
        diagnostics.clear();
        return prepare;
    };
    auto connect = [&] {
        const auto count = joins;
        announce();
        step(100);
        dispatched(count + 1);
        onlineQuest = true;
        set(net, 0x53748, sos.room);
        set(net, 0x583798, 1);
        set(net, 0x53388, 10);
        cb(who, true, 1);
        step(100);
        REQUIRE(requestPending() && logged("native room confirmed"));
    };
    command(Command::Cancel);
    step();
    REQUIRE(!cancels && logged("manual cancel refused"));
    autoSelection = false;
    begin();
    announce();
    advance(3);
    REQUIRE(!joins && logged("selection screen unavailable reason=missing"));
    REQUIRE(!accepts && !requestPending() && !cb && !logged("result=join_failed"));
    advance(100);
    REQUIRE(!joins && !accepts && !cancels && logged("selection screen timeout reason=missing"));
    REQUIRE(messages.back().find("任务选择界面") != std::string::npos);
    autoSelection = true;
    begin();
    set(defaultSelection, 0x2980, Address{1});
    announce();
    advance(1);
    REQUIRE(!joins && logged("selection callback occupied"));
    REQUIRE(nativeFailure() == NativeFailure::CallbackBusy);
    for (unsigned i = 0; i < 12; ++i) {
        const auto p = begin();
        const auto calls = finishCalls;
        connect();
        REQUIRE(nativeFailure() == NativeFailure::None);
        switch (i) {
        case 0: ++departureEvents; break;
        case 1: ++cancelEvents; break;
        case 2: ++manualSelections; break;
        case 3: set(net, 0x53748, sos.room + 1); break;
        case 4: set(q, 0x4C, sos.number + 1); break;
        case 5: set(q, 0x131FC, 1); break;
        case 6: ++simulatedStamp.modified; break;
        case 7: set(defaultSelection, 0x2980, Address{1}); break;
        case 8: set(defaultSelection, 0x28F0, 11); break;
        case 9: set(p, 0x0C, 9); break;
        case 10: set(defaultSelection, 0, Address{}); break;
        case 11: set(defaultSelection, 0x14, 0x1Bu); break;
        }
        for (int sample = 0; sample < 105 && requestPending(); ++sample) step(100);
        constexpr NativeFailure expected[] = {
            NativeFailure::Departed, NativeFailure::Cancelled, NativeFailure::ManualSelection,
            NativeFailure::DifferentRoom, NativeFailure::SelectionChanged, NativeFailure::SavePending,
            NativeFailure::PanelMenuBlocked, NativeFailure::CallbackBusy, NativeFailure::OriginalJoinActive,
            NativeFailure::PanelPrepareBlocked, NativeFailure::PanelSelectionChanged, NativeFailure::PanelSelectionChanged
        };
        REQUIRE(nativeFailure() == expected[i]);
        step(100);
        REQUIRE(nativeFailure() == NativeFailure::None);
        command(Command::Cancel);
        step();
        REQUIRE(finishCalls == calls && cancels == 0 && !requestPending());
        REQUIRE(!logged("result=standby") && logged("manual cancel refused"));
        if (i >= 5) REQUIRE(logged("result=panel_unconfirmed"));
    }
    const auto p = begin();
    const auto calls = finishCalls;
    connect();
    set(defaultSelection, 0x14, 9u);
    set(defaultSelection, 0x292C, 12345u);
    set(defaultSelection, 0x366C, 5);
    set(defaultSelection, 0x2918, 0);
    set(defaultSelection, 0x2920, 2);
    advance(8);
    REQUIRE(finishCalls == calls + 3 && !cancels && requestPending());
    REQUIRE(at<int>(defaultSelection, 0x366C) == 5 && at<int>(defaultSelection, 0x2918) == 0);
    REQUIRE(at<unsigned>(defaultSelection, 0x292C) == 12345 && at<int>(defaultSelection, 0x2920) == 2);
    REQUIRE(at<unsigned>(defaultSelection, 0x14) == 9);
    set(p, 0x14, 0x1Bu);
    advance(2);
    set(p, 0x14, 0xBu);
    advance(2);
    REQUIRE(!logged("result=standby"));
    set(p, 0x14, 0x1Bu);
    advance(4);
    REQUIRE(logged("result=standby") && !requestPending());
    set(p, 0x14, 0xBu);
    command(Command::Cancel);
    step();
    REQUIRE(!cancels && logged("reason=use_original_panel"));
    ++departureEvents;
    step();
    REQUIRE(logged("watch ended reason=departure_observed") && !followHunt().valid());
    // A callback that frees the selection window just before the panel
    // timeout must not strand the game midway through the original steps.
    const auto nearDeadline = begin();
    connect();
    const auto prior = finishCalls;
    set(defaultSelection, 0x2980, Address{1});
    advance(98);
    REQUIRE(requestPending() && finishCalls == prior);
    set(defaultSelection, 0x2980, Address{});
    advance(3);
    REQUIRE(requestPending() && finishCalls == prior + 3);
    set(nearDeadline, 0x14, 0x1Bu);
    advance(4);
    REQUIRE(logged("result=standby") && !logged("result=panel_unconfirmed"));
    REQUIRE(!requestPending() && !cancels);
    begin();
    connect();
    advance(100);
    REQUIRE(logged("result=panel_unconfirmed"));
    REQUIRE(messages.back().find("[HX601]") != std::string::npos);
    REQUIRE(nativeFailure() == NativeFailure::PanelNotVisible);
    command(Command::Status);
    step();
    REQUIRE(logged("status follow network_confirmed=1 panel_confirmed=0") && !cancels);
    command(Command::Cancel);
    step(2200);
    REQUIRE(!cancels && logged("reason=stale_command"));
    command(Command::Cancel);
    command(Command::Cancel);
    step();
    REQUIRE(cancels == 1 && logged("reason=already_requested"));
    step();
    REQUIRE(logged("manual cancel finished cleared=1") && !followHunt().valid());
    const auto late = begin();
    connect();
    command(Command::Off);
    advance(105);
    REQUIRE(logged("submitted before switch result=panel_unconfirmed"));
    REQUIRE(canOfferCancel());
    set(late, 0x14, 0x1Bu);
    advance(8);
    REQUIRE(logged("late_panel result=standby") && !canOfferCancel());
    set(late, 0x14, 0xBu);
    command(Command::Cancel);
    step();
    REQUIRE(cancels == 1 && logged("reason=use_original_panel"));
    command(Command::On);
    begin();
    announce();
    advance(1);
    const auto lastCalls = finishCalls;
    onlineQuest = true;
    set(net, 0x53748, sos.room);
    set(net, 0x583798, 1);
    advance(101);
    REQUIRE(!canOfferCancel() && logged("reason=no_accept_callback"));
    REQUIRE(messages.back().find("[HX602]") != std::string::npos);
    REQUIRE(nativeFailure() == NativeFailure::PanelNoCallback);
    REQUIRE(messages.back().find("/helpxdx cancel") == std::string::npos && lastCalls == finishCalls);
    REQUIRE(!backPulseCount());
}
