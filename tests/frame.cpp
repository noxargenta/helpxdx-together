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
}

int main() {
    Method table[10]{};
    table[9] = body;
    Object object{table};
    frame.object = &object;
    const auto start = reinterpret_cast<Address>(frameFixtureCode);
    base = start - mainTick;
    const auto tick = reinterpret_cast<Tick>(start);
    CHECK(inspectMain() == MainPath::Original);
    CHECK(!std::memcmp(frameFixtureCode + (mainBody - mainTick), mainBodyPattern.data(), mainBodyPattern.size()));
    CHECK(tick(&frame) == expectedValue && bodyCalls == 1);

    SafetyHookMid middle;
    CHECK(!prepareShared(middle, shared));
    auto entry = SafetyHookInline::create(tick, peer, SafetyHookInline::StartDisabled);
    CHECK(entry);
    original = entry->original<Tick>();
    CHECK(original && entry->enable());
    CHECK(inspectMain() == MainPath::Shared);
    std::array<unsigned char, mainBody - mainTick> saved{};
    std::memcpy(saved.data(), frameFixtureCode, saved.size());
    CHECK(prepareShared(middle, shared));
    CHECK(!middle.enabled());
    CHECK(middle.enable());
    CHECK(!std::memcmp(frameFixtureCode, saved.data(), saved.size()));
    CHECK(tick(&frame) == expectedValue);
    CHECK(peerCalls == 1 && sharedCalls == 1 && bodyCalls == 2);

    CHECK(middle.disable());
    CHECK(inspectMain() == MainPath::Shared);
    CHECK(tick(&frame) == expectedValue);
    CHECK(peerCalls == 2 && sharedCalls == 1 && bodyCalls == 3);
    CHECK(entry->disable());
    CHECK(inspectMain() == MainPath::Original);
    CHECK(tick(&frame) == expectedValue);
    CHECK(peerCalls == 2 && sharedCalls == 1 && bodyCalls == 4);
    std::puts("Shared frame hook preserved peer, original call and return value");
}
