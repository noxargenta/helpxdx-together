#include "together.hpp"
#include "record.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>

using namespace together;

namespace {
unsigned checks{};
#define CHECK(expr) do { ++checks; if (!(expr)) { std::fprintf(stderr, "%d failed %s\n", __LINE__, #expr); std::exit(1); } } while (0)
constexpr Party host{0x0186000000000101ULL, 0x0110000100000001ULL, 0x0110000100000001ULL};
constexpr Party member{host.hall, host.owner, host.owner + 1};
constexpr Hunt sos{host.hall + 1, 0x71023456789aULL, 66801};
constexpr Offer event{host.hall, host.owner, sos, 100, 100};
struct Team {
    Follower follow;
    Frame f{member, 100, 2000, {}, true};
    Team() {
        CHECK(follow.enabled());
        CHECK(follow.update(f).action == Action::None);
        f.remote = event;
    }
    Step next() { return follow.update(f); }
    void inspect() {
        auto s = next();
        CHECK(s.action == Action::Inspect && s.hunt == sos);
    }
};

void commands() {
    CHECK(parseCommand("/helpxdx on") == Command::On);
    CHECK(parseCommand(" /helpxdx status ") == Command::Status);
    CHECK(parseCommand("/helpxdx status now") == Command::Other);
    CHECK(parseCommand(" /helpxdx cancel ") == Command::Removed);
    CHECK(parseCommand(" /helpxdx reset ") == Command::Removed);
    CHECK(parseCommand("/helpxdx reset now") == Command::Other);
    CHECK(parseCommand("/helpxdx cancel now") == Command::Other);
    CHECK(parseCommand(" \t/helpxdx  off \r") == Command::Off);
    for (auto s : {"", " ", "on", "/helpxdx", "/helpxdx off now", "/helpxdxoff", "x/helpxdx off", "/helpxdx off!"})
        CHECK(parseCommand(s) == Command::Other);
    Team t;
    t.inspect();
    CHECK(t.follow.command(Command::Off) == Notice::Off);
    CHECK(!t.follow.enabled());
    CHECK(t.follow.command(Command::Off) == Notice::Off);
    CHECK(t.next().action == Action::None);
    CHECK(t.follow.command(Command::On) == Notice::On);
    t.inspect();
    CHECK(t.next().action == Action::None);
    CHECK(Follower{}.enabled());
}

void codec() {
    auto wire = encode(event);
    CHECK(wire.back() == 0);
    CHECK(std::string_view(wire.data()).size() == 91);
    CHECK(decode(wire.data()) == event);
    std::string w(wire.data());
    CHECK(!decode(w + "a"));
    for (size_t i = 0; i < w.size(); ++i) {
        CHECK(!decode(std::string_view(w).substr(0, i)));
        std::string bad(w);
        bad[i] = 'g';
        CHECK(!decode(bad));
    }
    CHECK(event.valid(member, 100));
    CHECK(!event.valid(host, 100));
    // The two PCs need not agree on Steam time, even during a long standby.
    Offer skewed = event;
    skewed.pulse = 3700;
    for (Seconds local : {98u, 1u, 0u, 86400u, 0xffffffffu}) {
        CHECK(event.valid(member, local));
        CHECK(skewed.valid(member, local));
    }
    auto o = event;
    o.issued = 0;
    CHECK(!o.valid(member, 116));
    o = event;
    o.pulse = 0;
    CHECK(o.valid(member, 116));
    o = event;
    o.owner++;
    CHECK(!o.valid(member, 100));
    o = event;
    o.hall++;
    CHECK(!o.valid(member, 100));
    o = event;
    o.hunt.room = host.hall;
    CHECK(!o.valid(member, 100));
    o.hunt.room = host.owner;
    CHECK(!o.valid(member, 100));
    o = event;
    o.hunt.started = 0;
    CHECK(!o.valid(member, 100));
}

void leader() {
    Leader l;
    l.selected(member, sos, 1000);
    CHECK(!l.update(member, 100, 1111, true, true, false).send);
    l.selected(host, sos, 1000);
    CHECK(!l.update(host, 100, 1100, true, false, false).send);
    auto c = l.update(host, 100, 1200, true, true, false);
    CHECK(c.send && decode(c.value.data()) == event);
    CHECK(!l.update(host, 100, 1250, true, true, false).send);
    CHECK(!l.update(host, 200, 2199, true, true, false).send);
    auto pulse = l.update(host, 100, 2200, true, true, false);
    CHECK(pulse.send && decode(pulse.value.data())->issued == 100);
    auto clear = l.update(host, 101, 2200, false, true, false);
    CHECK(clear.send && clear.value[0] == 0);
    CHECK(!l.update(host, 101, 2300, true, true, false).send);
    l.selected(host, sos, 3000);
    CHECK(l.update(host, 103, 3400, true, true, false).send);
    clear = l.update(host, 103, 3500, true, false, true);
    CHECK(clear.send && clear.value[0] == 0);
    l.selected(host, sos, 4000);
    CHECK(!l.update(host, 118, 18999, true, false, false).send && l.target() == sos);
    CHECK(!l.update(host, 119, 19000, true, false, false).send && l.target() == sos);
    auto late = l.update(host, 120, 20000, true, true, false);
    const auto first = decode(late.value.data());
    CHECK(late.send && first && first->issued == 120);
    auto held = l.update(host, 135, 35000, true, true, false);
    const auto ongoing = decode(held.value.data());
    CHECK(held.send && ongoing && l.publishing());
    CHECK(ongoing->sameEvent(*first) && ongoing->pulse == 135);
    clear = l.update(host, 0, 35100, true, false, false);
    CHECK(clear.send && !clear.value[0] && !l.target().valid());
    l.selected(host, sos, 36000);
    CHECK(!l.update(host, 165, 76000, true, false, false).send && l.target() == sos);
    CHECK(l.update(host, 166, 77000, true, true, false).send && l.publishing());
}

void independentClocks() {
    Leader leader;
    Team team;
    Seconds previousId{};
    Ms tick = 1000;
    for (Seconds server : {0u, 100u, 100u, 80u, 0u}) {
        leader.selected(host, sos, tick);
        auto first = leader.update(host, server, tick, true, true, false);
        team.f.remote = decode(first.value.data());
        CHECK(first.send && team.f.remote && team.f.remote->issued > previousId);
        previousId = team.f.remote->issued;
        team.f.now = 98; // V1.0.1 failed here when the host reported 100.
        team.inspect();
        tick += 3600000;
        auto later = leader.update(host, 0, tick, true, true, false);
        team.f.remote = decode(later.value.data());
        CHECK(later.send && team.f.remote && team.f.remote->issued == previousId);
        CHECK(team.f.remote->pulse > previousId);
        team.f.now = 0;
        team.f.tick += 9999;
        team.f.check = Check::Ready;
        CHECK(team.next().action == Action::Join);
        team.follow.submitted(true);
        team.f.joined = true;
        CHECK(team.next().notice == Notice::Joined);
        team.f.joined = false;
        team.f.idle = false;
        CHECK(team.next().notice == Notice::Busy);
        team.f.idle = true;
        auto clear = leader.update(host, server, ++tick, true, true, true);
        CHECK(clear.send && !clear.value[0] && !leader.publishing());
        // The follower may miss the empty frame between two selections.
    }
}

void follower() {
    Team t;
    t.inspect();
    CHECK(t.next().action == Action::None);
    t.f.check = Check::Menu;
    CHECK(t.next().action == Action::CloseMenu);
    CHECK(t.next().action == Action::None);
    t.f.tick += 240;
    CHECK(t.next().action == Action::CloseMenu);
    t.f.check = Check::Ready;
    CHECK(t.next().action == Action::Join);
    t.follow.submitted(true);
    CHECK(t.next().action == Action::None);
    t.f.joined = true;
    CHECK(t.next().notice == Notice::Joined);
    t.f.joined = false;
    t.f.idle = false;
    CHECK(t.next().notice == Notice::Busy);
    t.f.idle = true;
    // Reselect the same room after one second, with no gap in visibility.
    t.f.remote->pulse = t.f.remote->issued = t.f.now = 101;
    auto again = t.next();
    CHECK(again.action == Action::Inspect && again.decision == OfferDecision::Reselected);
    CHECK(t.next().action == Action::Join);
    t.follow.submitted(true);
    t.f.joined = true;
    CHECK(t.next().notice == Notice::Joined);
    t.f.joined = false;
    t.f.remote->pulse = t.f.now = 102;
    t.f.idle = false;
    CHECK(t.next().notice == Notice::Busy);
    t.f.idle = true;
    t.f.remote->hunt.room++;
    t.f.remote->issued = 102;
    CHECK(t.next().action == Action::Inspect);
    CHECK(t.next().action == Action::Join);
    t.follow.submitted(true);
    t.f.failed = true;
    CHECK(t.next().notice == Notice::Failed);
    t.f.failed = false;
    CHECK(t.next().notice == Notice::None);
}

void repeatedOffers() {
    Team t;
    t.inspect();
    t.f.check = Check::Ready;
    CHECK(t.next().action == Action::Join);
    t.follow.submitted(true);
    t.f.joined = true;
    CHECK(t.next().notice == Notice::Joined);
    t.f.joined = false;
    // On manual cancellation the same, unchanged broadcast becomes usable.
    t.f.idle = false;
    CHECK(t.next().notice == Notice::Busy);
    t.f.idle = true;
    t.inspect();
    CHECK(t.next().action == Action::Join);
    t.follow.submitted(false);
    CHECK(t.next().notice == Notice::Failed);
    CHECK(t.next().decision == OfferDecision::RetryDelay);
    t.f.remote.reset();
    t.next();
    t.f.remote = event;
    t.f.remote->pulse = t.f.remote->issued = t.f.now = 105;
    auto retry = t.next();
    CHECK(retry.action == Action::Inspect && retry.decision == OfferDecision::Reselected);
    t.f.check = Check::Unavailable;
    CHECK(t.next().notice == Notice::Unavailable);
    t.f.remote->issued = 103;
    CHECK(t.f.remote->valid(member, 105));
    CHECK(t.next().decision == OfferDecision::Older);
    t.f.remote.reset();
    t.next();
    t.f.remote = event;
    t.f.remote->pulse = 105;
    CHECK(t.next().decision == OfferDecision::Older);
    t.f.remote->pulse = t.f.remote->issued = t.f.now = 121;
    CHECK(t.next().decision == OfferDecision::Reselected);
    t.f.check = Check::Ready;
    CHECK(t.next().action == Action::Join);
    t.follow.submitted(true);
    // A newer offer must wait until the current request has a result.
    t.f.remote->hunt.room++;
    t.f.remote->pulse = t.f.remote->issued = t.f.now = 122;
    CHECK(t.next().decision == OfferDecision::InProgress);
    t.f.failed = true;
    CHECK(t.next().notice == Notice::Failed);
    t.f.failed = false;
    CHECK(t.next().action == Action::Inspect);
    CHECK(t.follow.target() == t.f.remote->hunt);

    Team busy;
    busy.f.idle = false;
    for (int i = 0; i < 601; ++i) {
        const auto step = busy.next();
        CHECK(step.notice == Notice::Busy && step.hunt == sos && step.action == Action::None);
        CHECK(busy.follow.stage() == Stage::Idle);
        busy.f.tick += 1000;
    }
    busy.f.idle = true;
    busy.inspect();
    CHECK(busy.follow.command(Command::Off) == Notice::Off);
    CHECK(busy.follow.command(Command::On) == Notice::On);
    busy.f.remote->issued = busy.f.remote->pulse = busy.f.now = 117;
    busy.inspect();
    busy.f.party.owner += 2;
    busy.f.remote->owner = busy.f.party.owner;
    busy.inspect();

    Team replacement;
    replacement.inspect();
    replacement.f.remote->hunt.room++;
    replacement.f.remote->issued = replacement.f.remote->pulse = replacement.f.now = 101;
    replacement.f.idle = false;
    CHECK(replacement.next().decision == OfferDecision::Busy);
    replacement.f.idle = true;
    CHECK(replacement.next().action == Action::Inspect);

    Team delayed;
    delayed.f.remote->issued = delayed.f.remote->pulse = delayed.f.now = 103;
    const auto latest = delayed.f.remote;
    delayed.inspect();
    delayed.f.remote = event;
    delayed.f.remote->hunt.room++;
    delayed.f.check = Check::Ready;
    CHECK(delayed.next().decision == OfferDecision::Older);
    CHECK(delayed.follow.stage() == Stage::Inspecting && delayed.follow.target() == sos);
    delayed.f.remote = latest;
    CHECK(delayed.next().action == Action::Join);
    delayed.follow.submitted(true);
    delayed.f.joined = true;
    CHECK(delayed.next().notice == Notice::Joined);
    delayed.f.remote = event;
    delayed.f.remote->hunt.room += 2;
    CHECK(delayed.next().decision == OfferDecision::Older);
}

void transientRetries() {
    Team t;
    for (unsigned round = 0; round < 40; ++round) {
        t.inspect();
        t.f.check = Check::Unavailable;
        CHECK(t.next().notice == Notice::Unavailable);
        t.f.tick += 4499;
        CHECK(t.next().decision == OfferDecision::RetryDelay);
        t.f.tick++;
    }
    t.inspect();
    t.f.check = Check::Ready;
    CHECK(t.next().action == Action::Join);
    t.follow.deferSubmission();
    t.f.tick += 10000;
    CHECK(t.next().notice == Notice::Expired);
    t.f.tick += 4499;
    CHECK(t.next().decision == OfferDecision::RetryDelay);
    t.f.tick++;
    t.inspect();
    CHECK(t.next().action == Action::Join);
    t.follow.submitted(true);
    t.f.tick += 300000;
    CHECK(t.next().action == Action::None && t.follow.stage() == Stage::Submitted);
    t.f.failed = true;
    CHECK(t.next().notice == Notice::Failed);
    t.f.failed = false;
    t.f.tick += 4499;
    CHECK(t.next().decision == OfferDecision::RetryDelay);
    t.f.tick++;
    t.inspect();
}

void eligibilityDenial() {
    for (bool atSubmit : {false, true}) {
        Team t;
        t.inspect();
        if (atSubmit) {
            t.f.check = Check::Ready;
            CHECK(t.next().action == Action::Join);
            t.follow.submitted(false);
        } else t.f.check = Check::Unavailable;
        t.f.ineligible = true;
        CHECK(t.next().notice == (atSubmit ? Notice::Failed : Notice::Unavailable));
        t.f.ineligible = false;
        CHECK(t.follow.ineligible(event));
        t.f.tick += 86400000;
        ++t.f.remote->pulse;
        CHECK(t.next().decision == OfferDecision::Ineligible);
        CHECK(t.follow.command(Command::Off) == Notice::Off);
        t.f.remote.reset();
        CHECK(t.next().action == Action::None);
        CHECK(t.follow.command(Command::On) == Notice::On);
        t.f.remote = event;
        CHECK(t.next().decision == OfferDecision::Ineligible);
        ++t.f.remote->hunt.started;
        CHECK(t.follow.ineligible(*t.f.remote));
        CHECK(t.next().decision == OfferDecision::Ineligible);
        ++t.f.remote->issued;
        ++t.f.remote->pulse;
        CHECK(!t.follow.ineligible(*t.f.remote));
        CHECK(t.next().decision == OfferDecision::Reselected);
        t.f.check = Check::Ready;
        CHECK(t.next().action == Action::Join);
    }
}

void pendingRequest() {
    Team team;
    team.inspect();
    team.f.check = Check::Ready;
    CHECK(team.next().action == Action::Join);
    team.follow.submitted(true);
    CHECK(team.follow.command(Command::Off) == Notice::Off);
    team.f.remote.reset();
    CHECK(team.next().action == Action::None && team.follow.stage() == Stage::Submitted);
    CHECK(team.follow.command(Command::On) == Notice::On);
    team.f.remote = event;
    team.f.remote->issued++;
    team.f.remote->hunt.room++;
    CHECK(team.next().decision == OfferDecision::InProgress);
    CHECK(team.follow.target() == sos);
    team.f.delayed = true;
    CHECK(team.next().notice == Notice::JoinDelayed);
    team.f.delayed = false;
    team.f.residual = true;
    CHECK(team.next().action == Action::Inspect);
    for (int i = 0; i < 20; ++i) {
        team.f.tick += 100;
        CHECK(team.next().action == Action::None);
    }
    team.f.residual = false;
    const auto action = team.next();
    CHECK(action.action == Action::Join && action.hunt == team.f.remote->hunt);
}

void edgeCases() {
    Team temporary;
    temporary.inspect();
    temporary.f.check = Check::Pending;
    temporary.f.tick += 300;
    CHECK(temporary.next().action == Action::None && temporary.follow.stage() == Stage::Inspecting);
    temporary.f.check = Check::Ready;
    CHECK(temporary.next().action == Action::Join);
    temporary.follow.submitted(true);
    temporary.f.joined = true;
    CHECK(temporary.next().notice == Notice::Joined);
    temporary.inspect();
    Team timeout;
    timeout.inspect();
    timeout.f.tick += 10000;
    CHECK(timeout.next().notice == Notice::Expired);
    CHECK(timeout.next().action == Action::None);
    Team replaced;
    replaced.inspect();
    replaced.f.remote->issued++;
    replaced.f.remote->pulse++;
    replaced.f.check = Check::Ready;
    CHECK(replaced.next().notice == Notice::Expired);
    CHECK(replaced.next().action == Action::Inspect);
    CHECK(replaced.next().action == Action::Join);
    Team stopped;
    stopped.inspect();
    CHECK(stopped.follow.command(Command::Status) == Notice::None && stopped.follow.enabled());
    CHECK(stopped.follow.command(Command::Off) == Notice::Off);
    CHECK(stopped.follow.command(Command::On) == Notice::On);
    stopped.inspect();
    Team busy;
    busy.f.idle = false;
    CHECK(busy.next().notice == Notice::Busy);
    busy.f.idle = true;
    busy.inspect();
    Team interrupted;
    interrupted.inspect();
    interrupted.f.idle = false;
    interrupted.f.check = Check::Ready;
    CHECK(interrupted.next().notice == Notice::Busy);
    Team switched;
    switched.inspect();
    switched.f.party.owner += 3;
    switched.f.check = Check::Ready;
    CHECK(switched.next().action == Action::None);
    CHECK(switched.follow.stage() == Stage::Idle);
    Team cancelled;
    cancelled.inspect();
    cancelled.f.remote.reset();
    cancelled.f.check = Check::Ready;
    CHECK(cancelled.next().notice == Notice::Expired);
    Team clockJump;
    clockJump.inspect();
    clockJump.f.now += 3600;
    clockJump.f.check = Check::Ready;
    CHECK(clockJump.next().action == Action::Join);
    Team failed;
    failed.inspect();
    failed.f.check = Check::Ready;
    CHECK(failed.next().action == Action::Join);
    failed.follow.submitted(false);
    CHECK(failed.next().notice == Notice::Failed);
    Team newPlayer;
    Follower late;
    CHECK(late.update(newPlayer.f).action == Action::Inspect);
    CHECK(late.update(newPlayer.f).action == Action::None);
}

std::string binary(const QuestRecord& r) {
    constexpr char table[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < r.size; i += 3) {
        unsigned v = (r.data[i] << 16) | (r.data[i + 1] << 8) | r.data[i + 2];
        out += table[v >> 18];
        out += table[(v >> 12) & 63];
        out += i + 1 < r.size ? table[(v >> 6) & 63] : '=';
        out += i + 2 < r.size ? table[v & 63] : '=';
    }
    return out;
}

void group() {
    Leader leader;
    std::array<Follower, 3> players;
    auto frame = [](unsigned i, Seconds when, std::optional<Offer> msg) {
        Party view{host.hall, host.owner, host.owner + i + 1};
        return Frame{view, when, Ms{when} * 1000, msg, true};
    };
    for (unsigned i = 0; i < 3; ++i) players[i].update(frame(i, 99, {}));
    leader.selected(host, sos, 99500);
    CHECK(!leader.update(host, 99, 99750, true, false, false).send);
    auto signal = leader.update(host, 100, 100000, true, true, false);
    CHECK(signal.send);
    auto msg = decode(signal.value.data());
    std::array<unsigned, 3> attempts{};
    // Two idle followers see the same SOS. The third is already on a quest.
    for (unsigned i = 0; i < 3; ++i) {
        auto f = frame(i, 100, msg);
        f.idle = i != 2;
        auto action = players[i].update(f);
        if (i < 2) CHECK(action.action == Action::Inspect && action.hunt == sos);
        else CHECK(action.notice == Notice::Busy);
    }
    for (unsigned second = 100; second <= 700; ++second) {
        auto change = leader.update(host, second, Ms{second} * 1000, true, true, false);
        if (change.send) msg = decode(change.value.data());
        for (unsigned i = 0; i < 3; ++i) {
            auto f = frame(i, second, msg);
            f.idle = i == 0 ? second <= 101 : i == 1 ? second <= 107 : second >= 699;
            f.check = Check::Ready;
            auto action = players[i].update(f);
            if (action.action == Action::Join) {
                ++attempts[i];
                CHECK(action.hunt == sos);
                players[i].submitted(true);
            }
            if (second == 101 && i < 2) {
                f.joined = i == 0;
                f.failed = i == 1;
                auto end = players[i].update(f);
                CHECK(end.notice == (i == 0 ? Notice::Joined : Notice::Failed));
            }
        }
    }
    CHECK(attempts[0] == 1 && attempts[1] == 2 && attempts[2] == 1);
    CHECK(msg && msg->sameEvent(event) && leader.target() == sos);
    auto clear = leader.update(host, 701, 701000, true, false, false);
    CHECK(clear.send && !clear.value[0] && !leader.target().valid());
    Follower late;
    auto stale = frame(0, 100, event);
    CHECK(late.update(stale).action == Action::Inspect);
    stale.now = 101;
    stale.remote->pulse = 101;
    CHECK(late.update(stale).action == Action::None);
    stale.remote->hunt.started++;
    stale.check = Check::Ready; // belongs to the old stamp
    const auto correction = late.update(stale);
    CHECK(correction.notice == Notice::None && correction.action != Action::Join);
    CHECK(late.stage() == Stage::Inspecting && late.target() == stale.remote->hunt);
    CHECK(!late.tracking(event));
    stale.tick += 10001;
    stale.check = Check::Ready;
    CHECK(late.update(stale).notice == Notice::Expired);
}

void records() {
    QuestRecord r{};
    r.size = 253;
    r.data[1] = 'A';
    r.data[40] = 7;
    r.data[249] = 4;
    r.data[204] = 1;
    for (unsigned i = 0; i < 4; ++i) r.data[192 - i] = std::uint8_t(sos.number >> (i * 8));
    for (unsigned i = 0; i < 8; ++i) r.data[212 - i] = std::uint8_t(sos.started >> (i * 8));
    auto text = binary(r);
    auto read = parseRecord("253", text);
    CHECK(read && read->data == r.data);
    CHECK(read->number() == sos.number);
    CHECK(read->start() == sos.started);
    CHECK(read->members() == 1);
    CHECK(read->verify(sos) == Check::Ready);
    for (auto size : {"", "-1", "0", "0253", "252", "254", "256", "253 ", "a53"})
        CHECK(!parseRecord(size, text));
    for (size_t i = 0; i < text.size(); ++i) {
        CHECK(!parseRecord("253", std::string_view(text).substr(0, i)));
        auto bad = text;
        bad[i] = '!';
        CHECK(!parseRecord("253", bad));
    }
    text[text.size() - 3] = 'B';
    CHECK(!parseRecord("253", text));
    Hunt wrong = sos;
    wrong.started++;
    CHECK(read->verify(wrong) == Check::Unavailable);
    wrong = sos;
    wrong.number++;
    CHECK(read->verify(wrong) == Check::Unavailable);
    r.data[249] = 5;
    CHECK(r.verify(sos) == Check::Unavailable);
    r.data[249] = 4;
    for (size_t i = 1; i < 4; ++i) {
        r.data[1 + 47 * i] = 'B';
        r.data[40 + 47 * i] = std::uint8_t(i + 10);
        CHECK(r.members() == i + 1);
        CHECK(r.verify(sos) == Check::Ready);
    }
    CHECK(r.members() == 4 && r.capacity() == 4);
    Team fullSnapshot;
    fullSnapshot.inspect();
    fullSnapshot.f.check = r.verify(sos);
    CHECK(fullSnapshot.next().action == Action::Join);
    fullSnapshot.follow.submitted(true);
    fullSnapshot.f.failed = true;
    CHECK(fullSnapshot.next().notice == Notice::Failed);
    CHECK(fullSnapshot.next().decision == OfferDecision::RetryDelay);
}
}

int main() {
    commands();
    codec();
    leader();
    independentClocks();
    follower();
    repeatedOffers();
    transientRetries();
    eligibilityDenial();
    pendingRequest();
    edgeCases();
    group();
    records();
    std::printf("Passed %u checks\n", checks);
}
