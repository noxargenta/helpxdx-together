#pragma once

// Replay the actual published wire value in the follower simulation. Keep
// the adapter and its history alive throughout all four selections.
void repeatHunts() {
    const Hunt first{host.hall + 11, 1700000112, 66845};
    const Hunt second{host.hall + 12, 1700000117, 66815};
    const Hunt fourth{host.hall + 13, 1700000128, first.number};
    const std::array<Hunt, 4> rooms{first, second, first, fourth};
    Offer firstOffer{};
    const auto initialJoins = joins;
    for (unsigned i = 0; i < rooms.size(); ++i) {
        sos = rooms[i];
        set(definition, 0x30, sos.number);
        const Id listedStart = sos.started - (i == 1 ? 1u : 0u);
        const auto expected = initialJoins + i + 1;
        partyView = host;
        resetHunter();
        step(100);
        REQUIRE(!broadcast && !requestPending());
        set(entry, 0x20, sos.room);
        set(fields, 0x110, sos.number);
        set(fields, 0x118, Id{1}); // Matches the first time field in fixture().
        set(fields, 0x120, listedStart);
        observeSelection(net, 0);
        set(q, 0x54, 1u);
        set(q, 0x4C, sos.number);
        set<BYTE>(net, 0x549D5, 1);
        step(100);
        REQUIRE(!broadcast);
        const auto members = i == 1 ? 1u : 2u;
        fixture(members);
        approvalReceived();
        for (unsigned n = 0; !broadcast && n < 10; ++n) step(100);
        REQUIRE(broadcast && broadcast->hunt == sos && broadcast->valid(member, secondsNow()));
        const Offer published = *broadcast;
        if (!i) firstOffer = published;
        if (i == 1) REQUIRE(published.hunt.started != listedStart && logged("host identity source=room_corrected"));
        if (i == 2) {
            REQUIRE(published.hunt == firstOffer.hunt && !published.sameEvent(firstOffer));
            REQUIRE(published.issued > firstOffer.issued + 15);
            REQUIRE(eventLabel(published) != eventLabel(firstOffer));
        }
        step(1000);
        REQUIRE(broadcast && broadcast->sameEvent(published) && broadcast->pulse > published.pulse);
        REQUIRE(eventLabel(*broadcast) == eventLabel(published));
        resetHunter();
        step();
        REQUIRE(!broadcast);

        // Switch the shared fixture to the other PC before delivering the offer.
        const auto prepare = idlePair();
        for (unsigned n = 0; n < 40; ++n) step(100);
        REQUIRE(residentBeforeOffer().window == object);
        broadcast = published;
        fixture(members);
        step();
        REQUIRE(broadcast->valid(member, secondsNow()) && roomRead == sos.room);
        REQUIRE(logged("offer accepted reason=reselected") == (i == 2));
        step(250);
        dispatched(expected);
        REQUIRE(currentNumber(q) == sos.number && logged("eligibility passed"));
        REQUIRE(!logged("result=standby") && !logged("SOS start time changed"));
        set(prepare, 0x14, 0x1Bu);
        set(net, 0x53388, 10);
        approvalReceived();
        REQUIRE(logged("result=standby") && !requestPending() && !cb);
        REQUIRE(at<Id>(net, 0x53748) == published.hunt.room && currentNumber(q) == published.hunt.number);

        // Recheck this same invitation after manual cancellation. Hold the
        // original save-window guard until a valid baseline is available.
        const auto sent = requests;
        resetHunter();
        addWindow(0, "uGUICommonSaveLoad");
        set(prepare, 0x14, 0xBu);
        for (unsigned n = 0; n < 45; ++n) step(100);
        REQUIRE(broadcast && broadcast->sameEvent(published) && broadcast->valid(member, secondsNow()));
        REQUIRE(requests == sent + 1 && joins == expected && accepts == expected && !requestPending());
        REQUIRE(!cancels && !backPulseCount());
        std::printf("round=%u sos=%08X aligned=%d joins=%u standby=1 duplicate_joins=0\n",
                    i + 1, huntLabel(sos), listedStart != sos.started, joins);
        broadcast.reset();
        step(100);
    }
    REQUIRE(joins == initialJoins + 4);
}
