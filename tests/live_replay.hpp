#pragma once

// Replay both sides of the December 16 reports with the release logging path.
bool liveReplay(std::string_view mode) {
    const auto hasCode = [](const char* code) {
        const std::string token = std::string("[") + code + "]";
        return !messages.empty() && messages.back().find(token) != std::string::npos &&
               messages.back().ends_with("。") &&
               logged(std::string("code=") + code);
    };
    if (mode == "long-host") {
        step();
        for (int i = 0; i < 3; ++i) {
            resetHunter();
            step();
            observeSelection(net, 0);
            set(q, 0x54, 1u);
            set(q, 0x4C, sos.number);
            set<BYTE>(net, 0x549D5, 1);
            fixture(2);
            step();
            REQUIRE(!broadcast);
            approvalReceived();
            REQUIRE(broadcast);
            const auto original = *broadcast;
            for (int j = 0; j < 600; ++j) step(1000);
            REQUIRE(broadcast && broadcast->sameEvent(original) && broadcast->pulse != original.pulse);
            // The game can leave the previous standby fields in place for one frame.
            if (i == 0) ++departureEvents;
            if (i == 1) {
                rejectClearOnce = true;
                ++cancelEvents;
            }
            if (i == 2) set<Address>(playerObject, 0x50, 0);
            step();
            if (i == 1) {
                REQUIRE(broadcast && logged("host clear deferred"));
                step(1100);
            }
            REQUIRE(!broadcast);
        }
        REQUIRE(logged("host stopped reason=departed") && logged("host stopped reason=cancelled"));
    } else if (mode == "clock-skew") {
        partyView = member;
        step();
        for (Seconds issued : {1u, 102u, 2400000000u}) {
            ++sos.room;
            fixture(2);
            broadcast = Offer{host.hall, host.owner, sos, issued, issued};
            clockMs += 100;
            update();
            clockMs += 350;
            update();
            REQUIRE(requestPending() && cb);
            approvalReceived();
            REQUIRE(!requestPending() && logged("result=standby"));
            broadcast.reset();
            resetHunter();
            step();
        }
        REQUIRE(joins == 3 && accepts == 3);
    } else if (mode == "late-selection" || mode == "selection-timeout") {
        partyView = member;
        autoSelection = false;
        removeOnRecheck = mode == "late-selection";
        if (removeOnRecheck) appendQuestWindow(defaultSelection);
        step();
        announce(2);
        step(350);
        REQUIRE(!requestPending() && !accepts && !joins);
        for (int i = 0; i < 90; ++i) step(100);
        if (removeOnRecheck) {
            appendQuestWindow(defaultSelection);
            step(100);
            step(100);
            dispatched(1);
            approvalReceived();
            REQUIRE(logged("result=standby") && !cancels && !logged("result=join_failed"));
        } else {
            step(650);
            REQUIRE(hasCode("HX301") && logged("total_ms=10000"));
            appendQuestWindow(defaultSelection);
            step(100);
            REQUIRE(!joins && !accepts && !cb);
        }
    } else if (mode == "lost-broadcast") {
        partyView = member;
        step();
        announce(2);
        broadcast.reset();
        step();
        REQUIRE(hasCode("HX101") && !joins);
        announce(2);
        ++broadcast->issued;
        step(1100);
        REQUIRE(hasCode("HX102") && !joins);
        step();
        step(100);
        dispatched(1);
        broadcast.reset();
        approvalReceived();
        REQUIRE(joins == 1 && !cancels && logged("result=standby"));
    } else if (mode == "notice-codes") {
        partyView = member;
        step();
        allow = false;
        announce(2);
        step(100);
        REQUIRE(hasCode("HX401") && !accepts);
        resetHunter();
        freshRoom = false;
        failedRoom = true;
        announce(2);
        for (int i = 0; i < 35; ++i) step(100);
        REQUIRE(hasCode("HX202") && logged("queries=3") && !joins);
        freshRoom = true;
        failedRoom = false;
        announce(2);
        step(100);
        dispatched(1);
        cb(who, false, 255);
        step();
        REQUIRE(hasCode("HX501") && logged("native join callback accepted=0 code=255"));
        REQUIRE(logged("Steam room callback observed") && logged("eligibility passed"));
        resetHunter();
        announce(2);
        onlineHall = false;
        step(100);
        REQUIRE(hasCode("HX104") && !requestPending());
    } else return false;
    return true;
}
