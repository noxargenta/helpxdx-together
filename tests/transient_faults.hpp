#pragma once

// The fixture raises a single exception at the specified native boundary.
// Remain in the same session throughout, without toggling the plugin.
void transientFaults(std::string_view scenario) {
    partyView = member;
    failNoticeOnce = scenario == "fault-notice";
    step();
    unsigned completed = 0;
    if (scenario == "fault-notice") {
        for (unsigned i = 0; i < 50; ++i) step(100);
        REQUIRE(!failNoticeOnce && messages.empty() && logged("local notice fault"));
        REQUIRE(logged("local notice (log only)"));
        command(Command::Status);
        step();
        REQUIRE(logged("manual status enabled=1") && messages.size() == 1);
        REQUIRE(messages.back().find(TOGETHER_VERSION) != std::string::npos && priority.back());
    } else if (scenario == "fault-category") {
        failCategoryOnce = true;
        announce(2);
        step(150);
        REQUIRE(!failCategoryOnce && logged("quest category fault") && logged("result=unavailable"));
        // A heartbeat for the rejected offer cannot trigger a second attempt.
        for (unsigned i = 0; i < 10; ++i) step(100);
        REQUIRE(requests == 1 && !validators && !accepts && !joins && !cancels);
        REQUIRE(!requestPending() && !cb && idle(net, q));
        REQUIRE(!at<BYTE>(net, 0x549D5) && !at<BYTE>(net, 0x5837A2));
    } else {
        REQUIRE(scenario == "fault-name");
        announce(2);
        step(150);
        dispatched(1);
        failNameOnce = true;
        approvalReceived();
        REQUIRE(!failNameOnce && logged("quest name fault") && logged("result=standby"));
        REQUIRE(!requestPending() && !cb && currentNumber(q) == sos.number && !cancels);
        REQUIRE(messages.size() == 1 && priority.back());
        REQUIRE(messages.back() == "[helpxdx-together] 已跟随所长接取救援任务，请自行确认出发。");
        ++completed;
        broadcast.reset();
        resetHunter();
        step();
    }
    diagnostics.clear();
    const auto before = messages.size();
    announce(2);
    step(150);
    dispatched(completed + 1);
    approvalReceived();
    REQUIRE(logged("result=standby") && !requestPending() && !cb && !cancels);
    REQUIRE(currentNumber(q) == sos.number && messages.size() == before + 1 && priority.back());
    REQUIRE(messages.back() == "[helpxdx-together] 已跟随所长接取「黑龙」，请自行确认出发。");
}
