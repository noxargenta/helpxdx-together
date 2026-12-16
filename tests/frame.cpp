#include "frame_hook.hpp"

#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace together::mhw;

// Use a data label at the exact proc start, avoiding incremental linker thunks.
extern "C" const unsigned char frameFixtureCode[];

namespace {
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

struct Object;
using Method = unsigned (*)(Object*);
struct Object { Method* table; };
struct Frame {
    unsigned char padding[0xAF888];
    Object* object;
};
static_assert(offsetof(Frame, object) == 0xAF888);
using Tick = unsigned (*)(Frame*);
Tick original{};
Frame frame{};
unsigned peerCalls{}, sharedCalls{}, bodyCalls{};
constexpr unsigned expectedValue = 0xABCDEF12u;

unsigned body(Object* object) {
    CHECK(object == frame.object);
    ++bodyCalls;
    return expectedValue;
}

unsigned peer(Frame* current) {
    CHECK(current == &frame);
    ++peerCalls;
    return original(current);
}

void shared(SafetyHookContext& context) {
    CHECK(context.rbx == reinterpret_cast<Address>(&frame));
    ++sharedCalls;
}

// Capture the fixture through its virtual call, including both hook sites.
constexpr auto bodyOffset = mainBody - mainTick;
using Snapshot = std::array<unsigned char, bodyOffset + 13>;
Snapshot snapshot() {
    Snapshot bytes{};
    std::memcpy(bytes.data(), frameFixtureCode, bytes.size());
    return bytes;
}

void checkTick(Tick tick, bool withPeer, bool withShared) {
    const auto beforePeer = peerCalls, beforeShared = sharedCalls, beforeBody = bodyCalls;
    CHECK(tick(&frame) == expectedValue);
    CHECK(peerCalls == beforePeer + withPeer);
    CHECK(sharedCalls == beforeShared + withShared);
    CHECK(bodyCalls == beforeBody + 1);
}

void exerciseShared(Tick tick, bool withPeer) {
    const auto saved = snapshot();
    SafetyHookMid middle;
    CHECK(prepareShared(middle, shared));
    CHECK(!middle.enabled() && snapshot() == saved);
    checkTick(tick, withPeer, false);

    CHECK(middle.enable() && middle.enabled());
    CHECK(!std::memcmp(frameFixtureCode, saved.data(), bodyOffset));
    for (unsigned i = 0; i < 5; ++i) checkTick(tick, withPeer, true);

    CHECK(middle.disable() && !middle.enabled());
    CHECK(snapshot() == saved);
    checkTick(tick, withPeer, false);
}
}

int main() {
    Method table[10]{};
    table[9] = body;
    Object object{table};
    frame.object = &object;
    const auto start = reinterpret_cast<Address>(frameFixtureCode);
    base = start - mainTick;
    const auto tick = reinterpret_cast<Tick>(start);
    const auto initial = snapshot();
    checkTick(tick, false, false);
    exerciseShared(tick, false);
    CHECK(snapshot() == initial);

    auto entry = SafetyHookInline::create(tick, peer, SafetyHookInline::StartDisabled);
    CHECK(entry);
    original = entry->original<Tick>();
    CHECK(original && entry->enable());
    const auto withPeer = snapshot();
    CHECK(withPeer != initial);
    exerciseShared(tick, true);
    CHECK(snapshot() == withPeer);
    checkTick(tick, true, false);
    CHECK(entry->disable());
    CHECK(snapshot() == initial);
    checkTick(tick, false, false);
    std::puts("One update per frame with and without a peer, both hook sites restored");
}
