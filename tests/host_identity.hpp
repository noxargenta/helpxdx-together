#pragma once

// The simulated list and Steam cache intentionally contain different start stamps.
// Only a verified cache for the joined quest may supply the first published stamp.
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

        // A late valid cache must not rewrite either a calibrated or a fallback offer.
        sos.started = listed.started + 13;
        fixture(2);
        sos = listed;
        step(1100);
        REQUIRE(broadcast && broadcast->sameEvent(first) && broadcast->pulse > first.pulse);
        const auto heartbeat = broadcast->pulse;
        observeSelection(net, 0);
        step(1100);
        REQUIRE(broadcast && broadcast->sameEvent(first) && broadcast->pulse > heartbeat);
        blob.clear();
        step(1100);
        REQUIRE(broadcast && broadcast->sameEvent(first) && broadcast->valid(member, secondsNow()));
        REQUIRE(!requests && !joins && !accepts && !cancels);
    }
    resetHunter();
    step();
    REQUIRE(!broadcast);
}
