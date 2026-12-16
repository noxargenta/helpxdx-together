#pragma once

// Each case is invoked with a fresh process. Hold the same offer throughout
// unless the host explicitly reselects. The fixture's clock advances locally.
bool replayRejoin(std::string_view mode) {
    auto count = [](std::string_view part) {
        unsigned n = 0;
        for (const auto& m : messages) if (m.find(part) != std::string::npos) ++n;
        return n;
    };
    auto advance = [](unsigned n) { while (n--) step(100); };
    auto status = [] {
        diagnostics.clear();
        command(Command::Status);
        step();
    };
    auto offer = [] {
        fixture(2);
        broadcast = Offer{host.hall, host.owner, sos, 1, 1};
    };
    if (mode == "no-commands") {
        attachHooks([](Address a) { return a != sendText; });
        REQUIRE(!features.commands && features.follow && features.host);
        step();
        advance(52);
        REQUIRE(count("不要发送") == 1 && !count("/helpxdx off"));
        observeSelection(net, 0);
        set(q, 0x54, 1u);
        set(q, 0x4C, sos.number);
        set<BYTE>(net, 0x549D5, 1);
        step();
        approvalReceived();
        REQUIRE(broadcast && broadcast->hunt == sos);
        resetHunter();
        step();
        REQUIRE(!broadcast);
    }
    partyView = member;
    if (mode == "entry") offer();
    step();
    if (mode == "busy-minute" || mode == "busy-long") {
        set(q, 0x54, 1u);
        set(q, 0x4C, 999u);
        announce(2);
        advance(mode == "busy-long" ? 6300 : 600);
        REQUIRE(!requests && !joins && count("[HX107]") == 1 && count("自动尝试跟随") == 1);
        status();
        REQUIRE(logged("catchup=waiting_idle"));
        ++cancelEvents;
        resetHunter();
        advance(3);
        dispatched(1);
        REQUIRE(count("已恢复空闲") == 1 && !cancels);
    } else if (mode == "entry" || mode == "no-commands") {
        if (mode != "entry") announce(2);
        advance(3);
        dispatched(1);
        approvalReceived();
        REQUIRE(logged("result=standby"));
    } else if (mode == "reenable") {
        command(Command::Off);
        announce(2);
        advance(300);
        REQUIRE(!requests);
        command(Command::On);
        advance(3);
        dispatched(1);
    } else if (mode == "cancel-rejoin" || mode == "off-before-cancel") {
        announce(2);
        step(100);
        dispatched(1);
        approvalReceived();
        advance(100);
        REQUIRE(joins == 1 && !count("[HX107]"));
        if (mode == "off-before-cancel") {
            command(Command::Off);
            step();
        }
        ++cancelEvents;
        resetHunter();
        // After cancelling, the closed native selector can retain the last
        // completed step. The default reset fixture would erase this state.
        set(defaultSelection, 0x14, 9u);
        set(defaultSelection, 0x366C, 5);
        set(defaultSelection, 0x2980, Address{1});
        REQUIRE(menuState(manager) == Menu::Back);
        set(defaultSelection, 0x2980, Address{});
        set(defaultSelection, 0x28F0, 11);
        REQUIRE(menuState(manager) == Menu::Back);
        set(defaultSelection, 0x28F0, 0);
        set(defaultSelection, 0x366C, 6);
        REQUIRE(menuState(manager) == Menu::Back);
        set(defaultSelection, 0x366C, 5);
        for (int i = 0; i < 200; ++i) {
            step(100);
            keyboardUpdated(keyboard);
        }
        REQUIRE(!backPulseCount() && !count("[HX306]"));
        REQUIRE(!cancels);
        if (mode == "off-before-cancel") REQUIRE(joins == 1 && !requestPending());
        else {
            dispatched(2);
            approvalReceived();
            REQUIRE(!requestPending() && !cb);
            ++cancelEvents;
            resetHunter();
            set(defaultSelection, 0x14, 9u);
            set(defaultSelection, 0x366C, 5);
            announce(2);
            advance(3);
            dispatched(3);
            REQUIRE(at<int>(defaultSelection, 0x366C) == 5 && !backPulseCount());
        }
    } else if (mode == "retry-room" || mode == "retry-window" || mode == "retry-submit") {
        if (mode == "retry-room") { freshRoom = false; failedRoom = true; }
        if (mode == "retry-window") autoSelection = false;
        if (mode == "retry-submit") acceptJoin = false;
        announce(2);
        if (mode == "retry-submit") {
            step(100);
            step();
            REQUIRE(!requestPending() && joins == 1 && cancels == 1);
            acceptJoin = true;
        } else {
            advance(300);
            REQUIRE(!joins && requests > 0 && requests < 20);
            REQUIRE(count(mode == "retry-room" ? "[HX202]" : "[HX301]") == 1);
        }
        freshRoom = true;
        failedRoom = false;
        autoSelection = true;
        advance(60);
        dispatched(mode == "retry-submit" ? 2 : 1);
    } else if (mode == "pending-latest") {
        announce(2);
        step(100);
        dispatched(1);
        const auto original = sos;
        announce(2);
        announce(2);
        advance(370);
        REQUIRE(joins == 1 && requestPending() && roomJoined == original.room);
        const auto latest = sos;
        sos = original;
        approvalReceived();
        sos = latest;
        resetHunter();
        advance(5);
        dispatched(2);
        REQUIRE(roomJoined == latest.room && requests == 2);
    } else if (mode == "two-slots") {
        announce(2);
        fixture(2, 2);
        step(100);
        dispatched(1);
        REQUIRE(count("2/2") == 1 && count("最多允许2人") == 1);
        cb(who, false, 0);
        step();
        REQUIRE(count("[HX514]") && count("接待员"));
        fixture(1, 2);
        advance(50);
        dispatched(2);
        REQUIRE(count("1/2") == 1);
    } else if (mode == "denied") {
        allow = false;
        announce(2);
        advance(400);
        REQUIRE(requests == 1 && !joins && count("[HX401]") == 1 && count("HR") && count("剧情"));
        status();
        REQUIRE(logged("catchup=ineligible"));
        allow = true;
        command(Command::Off);
        step();
        command(Command::On);
        advance(100);
        REQUIRE(requests == 1 && !joins);
        ++broadcast->issued;
        advance(3);
        dispatched(1);
    } else if (mode == "conflict") {
        autoSelection = false;
        appendQuestWindow(defaultSelection);
        appendQuestWindow(defaultSelection);
        installQuestType(base + questSelectTable, 3, "uGUIQuestSelectExtra");
        announce(2);
        advance(102);
        REQUIRE(!joins && !accepts && count("[HX303]") == 1);
        REQUIRE(logged("type_conflict") && logged("duplicates=1") && logged("conflicts=1") &&
                logged("method=") && logged("candidates=1") && logged("code=HX303"));
    } else if (mode == "resident-rejoin") {
        menu("uGUICommonSaveLoad");
        set(object, 0x14, 0xBu);
        set(object, 0x0C, 8u);
        set(object, 8, 1u);
        announce(2);
        advance(100);
        REQUIRE(!joins && !cancels);
        advance(60);
        dispatched(1);
        REQUIRE(logged("stable save UI observed before offer"));
    } else if (mode == "removed") {
        announce(2);
        step(100);
        dispatched(1);
        advance(320);
        for (auto input : {"/helpxdx reset", "/helpxdx cancel"}) {
            REQUIRE(handleChat(singleton(chat), input));
            step();
            REQUIRE(!cancels && requestPending() && messages.back().find("已移除") != std::string::npos);
        }
        REQUIRE(!handleChat(singleton(chat), "hello") && !handleChat(singleton(chat), "/helpxdx cancel later"));
        approvalReceived();
        REQUIRE(!requestPending() && logged("result=standby"));
    } else if (mode == "live-status") {
        status();
        REQUIRE(logged("last_offer=not_seen") && logged("last_query=not_seen") && logged("last_join=not_seen"));
        announce(2);
        status();
        REQUIRE(logged("last_offer=received") && logged("received_local=") && logged("event="));
        step(100);
        dispatched(1);
        status();
        REQUIRE(logged("last_query=") && logged("callback=success") && logged("catchup=waiting_join"));
        approvalReceived();
        status();
        REQUIRE(logged("catchup=success") && logged("last_panel=") && logged("last_join="));
        REQUIRE(!logged(std::to_string(member.me)) && !logged(std::to_string(sos.room)) && !logged(blob));
        for (const auto& line : diagnostics) std::puts(line.c_str());
    } else return false;
    return true;
}
