#pragma once

// Included in tests/game.cpp's fixture namespace. Each scenario has a fresh
// process, but the party change within it must preserve the capability limits.
void compatPaths(std::string_view scenario) {
    const bool mayLead = scenario != "compat-follower" && scenario != "compat-commands";
    const bool mayFollow = scenario == "compat-follower" || scenario == "compat-notices";
    const bool hasNotices = scenario != "compat-notices" && scenario != "compat-combined";
    failNotice = !hasNotices;
    attachHooks([&](Address site) {
        if (site == joinResult) return mayLead;
        if (site == getRecord) return mayFollow;
        return true;
    });
    REQUIRE(features.commands && features.host == mayLead && features.follow == mayFollow);
    const std::string caps = std::string("capabilities host=") + (mayLead ? "1" : "0") +
        " follow=" + (mayFollow ? "1" : "0") + " commands=1 notices=" + (hasNotices ? "1" : "0");

    // A faulting output channel must fall back to logging without interrupting the frame.
    partyView = host;
    step();
    for (unsigned i = 0; i < 55; ++i) step(100);
    if (hasNotices) {
        REQUIRE(messages.size() == 1);
    } else {
        REQUIRE(messages.empty() && logged("local notice (log only)"));
        REQUIRE(!logged("startup notice submitted to local chat"));
    }
    const auto status = [&](bool enabled, std::string_view id) {
        diagnostics.clear();
        const auto before = messages.size();
        command(Command::Status);
        step();
        REQUIRE(logged(id) && logged(caps));
        REQUIRE(logged(enabled ? "manual status enabled=1" : "manual status enabled=0"));
        if (hasNotices) {
            REQUIRE(messages.size() == before + 1);
            REQUIRE(messages.back().find(TOGETHER_VERSION) != std::string::npos);
        } else {
            REQUIRE(messages.empty() && logged("local notice (log only)"));
        }
    };
    command(Command::Off);
    step();
    status(false, "id=1");
    command(Command::On);
    step();
    status(true, "id=2");

    // Present a genuine selected row and approval even to a disabled host.
    // An unapproved selection must never be published in either mode.
    observeSelection(net, 0);
    set(q, 0x54, 1u);
    set(q, 0x4C, sos.number);
    set<BYTE>(net, 0x549D5, 1);
    fixture(2);
    step();
    REQUIRE(!broadcast);
    approvalReceived();
    if (mayLead) {
        REQUIRE(broadcast && broadcast->valid(member, secondsNow()) && broadcast->hunt == sos);
        REQUIRE(logged("host published SOS"));
        command(Command::Off);
        step();
        REQUIRE(!broadcast);
        command(Command::On);
        step();
    } else {
        REQUIRE(!broadcast && !logged("host published SOS"));
    }
    REQUIRE(!requests && !accepts && !joins && !cancels);

    // A disabled notification channel must not prevent room validation,
    // submission or the final, independently observed standby confirmation.
    resetHunter();
    partyView = member;
    if (!hasNotices) set<Address>(base, chat, 0);
    step();
    if (!mayFollow) menu("uGUIKitchen01");
    announce(2);
    step(150);
    if (mayFollow) {
        REQUIRE(requests == 1 && roomRead == sos.room);
        dispatched(1);
        REQUIRE(!logged("result=standby"));
        approvalReceived();
        REQUIRE(logged("result=standby") && !requestPending() && !cb);
        REQUIRE(currentNumber(q) == sos.number && joins == 1 && !cancels);
        if (hasNotices) REQUIRE(messages.back().find("自行确认出发") != std::string::npos);
    } else {
        for (unsigned i = 0; i < 12; ++i) {
            keyboardUpdated(keyboard);
            step(100);
        }
        REQUIRE(!requests && !roomRead && !validators && !joins && !accepts && !cancels);
        REQUIRE(!requestPending() && !cb && !backPulseCount());
        REQUIRE(currentNumber(q) == 0xFFFFFFFFu);
    }
    if (!hasNotices) REQUIRE(messages.empty());
}
