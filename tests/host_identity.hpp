#pragma once

// The simulated list and Steam cache intentionally contain different start stamps.
// Only a verified cache for the joined quest may supply a published stamp.
void hostIdentity() {
    enum class Cache { Different, Missing, Zero, OtherQuest, Empty, Corrupt, Full };
    partyView = host;
    step();
    for (const auto kind : {Cache::Different, Cache::Missing, Cache::Zero, Cache::OtherQuest,
                            Cache::Empty, Cache::Corrupt, Cache::Full}) {
        resetHunter();
        step();
        REQUIRE(!broadcast);
        ++sos.room;
        sos.started += 20;
        const Hunt listed = sos;
        set(entry, 0x20, listed.room);
        set(fields, 0x110, listed.number);
        set(fields, 0x120, listed.started);
        observeSelection(net, 0);
        set(q, 0x54, 1u);
        set(q, 0x4C, listed.number);
        set<BYTE>(net, 0x549D5, 1);
        step();
        REQUIRE(!broadcast);

        sos.started = kind == Cache::Zero ? 0 : listed.started + 7;
        if (kind == Cache::OtherQuest) ++sos.number;
        fixture(kind == Cache::Empty ? 0u : kind == Cache::Full ? 4u : 2u);
        if (kind == Cache::Missing) blob.clear();
        if (kind == Cache::Corrupt) blob[0] = '!';
        const Hunt expected = kind == Cache::Different || kind == Cache::Full ? sos : listed;
        sos = listed;
        approvalReceived();
        REQUIRE(broadcast && broadcast->hunt == expected);
        REQUIRE(broadcast->valid(member, secondsNow()) && broadcast->issued == broadcast->pulse);
        const auto first = *broadcast;
        if (kind == Cache::Full) {
            const auto record = parseRecord("253", blob);
            REQUIRE(record && record->members() == 4 && record->capacity() == 4);
            REQUIRE(record->verify(first.hunt) == Check::Ready);
        }

        // Invalid records must never replace the last verified identity.
        sos.started = listed.started + 11;
        ++sos.number;
        fixture(2);
        sos = listed;
        step(1100);
        REQUIRE(broadcast && broadcast->hunt == expected);
        fixture(0);
        step(1100);
        REQUIRE(broadcast && broadcast->hunt == expected);

        // A late valid record corrects both a calibrated and a fallback offer.
        sos.started = listed.started + 13;
        const auto corrected = sos;
        fixture(2);
        sos = listed;
        step(1100);
        REQUIRE(broadcast && broadcast->hunt == corrected && broadcast->issued == first.issued);
        REQUIRE(broadcast->pulse > first.pulse && eventLabel(*broadcast) == eventLabel(first));
        const auto heartbeat = broadcast->pulse;
        observeSelection(net, 0);
        step(1100);
        REQUIRE(broadcast && broadcast->hunt == corrected && broadcast->issued == first.issued && broadcast->pulse > heartbeat);
        blob.clear();
        step(1100);
        REQUIRE(broadcast && broadcast->hunt == corrected && broadcast->issued == first.issued && broadcast->valid(member, secondsNow()));
        REQUIRE(!requests && !joins && !accepts && !cancels);
    }
    resetHunter();
    step();
    REQUIRE(!broadcast);
}

// Replay both copies of the same invitation through the real adapter. The
// follower sees the updated room data before the host's correction arrives.
void standbyStampReplay() {
    sos.number = 66845;
    set(fields, 0x110, sos.number);
    set(definition, 0x30, sos.number);
    step();
    observeSelection(net, 0);
    set(q, 0x54, 1u);
    set(q, 0x4C, sos.number);
    set<BYTE>(net, 0x549D5, 1);
    fixture(1);
    approvalReceived();
    REQUIRE(broadcast && broadcast->hunt == sos);
    const auto initial = *broadcast;
    step(5000);
    ++sos.started;
    fixture(2);
    step(5000);
    REQUIRE(broadcast && broadcast->hunt == sos && broadcast->issued == initial.issued && !requests);
    const auto revised = *broadcast;
    resetHunter();
    step();
    REQUIRE(!broadcast);

    const auto prepare = idlePair();
    appendQuestWindow(defaultSelection);
    set(defaultSelection, 0x14, 9u);
    set(defaultSelection, 0x366C, 5);
    for (int i = 0; i < 40; ++i) step(100);
    REQUIRE(residentBeforeOffer().window == object);
    broadcast = initial;
    step();
    for (int i = 0; i < 22; ++i) step(100);
    REQUIRE(requests == 3 && !validators && !joins && logged("SOS start time changed"));
    broadcast = revised;
    for (int i = 0; i < 20; ++i) {
        step(100);
        keyboardUpdated(keyboard);
    }
    dispatched(1);
    REQUIRE(!backPulseCount() && !logged("code=HX102") && !logged("code=HX306"));
    broadcast = initial;
    step(1200);
    broadcast = revised;
    step(1200);
    dispatched(1);
    set(prepare, 0x14, 0x1Bu);
    approvalReceived();
    REQUIRE(!requestPending() && logged("result=standby"));
    broadcast = initial;
    step();
    REQUIRE(joins == 1 && !logged("code=HX107"));
}

// A correction can coincide with closing a real menu, including on the last
// frame of a lookup. Do not report a menu timeout or a host reselection.
void lateStampReplay() {
    partyView = member;
    step();
    for (const Ms arrival : {9000u, 10000u}) {
        diagnostics.clear();
        menu("uGUIStartMenu");
        announce(2);
        step(100);
        REQUIRE(logged("closing menu"));
        menu("uGUIHudItemBase");
        ++sos.started;
        broadcast->hunt = sos;
        fixture(2);
        const auto before = joins;
        step(arrival - 100);
        step(100);
        REQUIRE(joins == before && !logged("code=HX306") && !logged("code=HX102"));
        REQUIRE(logged("code=HX208"));
        for (int i = 0; i < 50; ++i) step(100);
        dispatched(before + 1);
        approvalReceived();
        broadcast.reset();
        resetHunter();
        step();
    }
}
