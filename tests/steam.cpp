#include "steam.hpp"
#include "version.hpp"
#include <vector>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace together;

namespace {
unsigned checks{};
#define CHECK(expr) do { ++checks; if (!(expr)) { std::fprintf(stderr, "%d failed %s\n", __LINE__, #expr); std::exit(1); } } while (0)
constexpr Party host{0x0186000000000031ULL, 0x0110000100000001ULL, 0x0110000100000001ULL};
constexpr Hunt sos{host.hall + 1, 1700000112, 66801};
constexpr Offer notice{host.hall, host.owner, sos, 110, 110};

struct EventSink {
    virtual void Run(void*) = 0;
    virtual void Run(void*, bool, std::uint64_t) = 0;
    virtual int GetCallbackSizeBytes() = 0;
    unsigned char flags;
    int type;
};
struct Update {
    Id room;
    Id member;
    unsigned char success;
};
EventSink* listener{};
int subscriptions{};
int count = 3;
int handle = 0;
Seconds now{};
Id me{}, owner = host.owner;
std::string data;
std::string metadata;
Id requested{};
bool available = true, failContext{}, failClock{}, failRead{};
int user, utils, matchmaking;
unsigned contextCalls{}, getterCalls{};
void* userPtr{&user};
void* utilsPtr{&utils};
void* mmPtr{&matchmaking};
}

#define FLAT extern "C" __declspec(dllexport)
FLAT int SteamAPI_GetHSteamUser() { return handle; }
FLAT void** SteamInternal_ContextInit(void* descriptor) {
    using namespace together::mhw;
    ++contextCalls;
    const auto offset = reinterpret_cast<Address>(descriptor) - base;
    if (offset == steamUserContext) {
        if (failContext) RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
        return &userPtr;
    }
    if (offset == steamUtilsContext) return &utilsPtr;
    CHECK(offset == steamMatchmakingContext);
    return &mmPtr;
}
FLAT void* SteamAPI_SteamUser_v020() { ++getterCalls; return &user; }
FLAT void* SteamAPI_SteamUtils_v009() { return utilsPtr; }
FLAT void* SteamAPI_SteamMatchmaking_v009() { return &matchmaking; }
FLAT void SteamAPI_RegisterCallback(void* p, int type) {
    listener = static_cast<EventSink*>(p);
    CHECK(type == 505 && listener->type == type && !listener->flags);
    CHECK(listener->GetCallbackSizeBytes() == sizeof(Update));
    listener->flags = 1;
    ++subscriptions;
}
FLAT Id SteamAPI_ISteamUser_GetSteamID(void* p) { CHECK(p == &user); return me; }
FLAT Id SteamAPI_ISteamMatchmaking_GetLobbyOwner(void* p, Id hall) {
    CHECK(p == &matchmaking && hall == host.hall);
    return owner;
}
FLAT int SteamAPI_ISteamMatchmaking_GetNumLobbyMembers(void* p, Id hall) {
    CHECK(p == &matchmaking && hall == host.hall);
    return count;
}
FLAT Seconds SteamAPI_ISteamUtils_GetServerRealTime(void* p) {
    CHECK(p == &utils);
    if (failClock) RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
    return now;
}
FLAT const char* SteamAPI_ISteamMatchmaking_GetLobbyMemberData(void* p, Id hall, Id member, const char* key) {
    CHECK(p == &matchmaking && hall == host.hall);
    CHECK(member == owner && std::strcmp(key, "helpxdx.together.v1") == 0);
    if (failRead) RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
    return metadata.c_str();
}
FLAT void SteamAPI_ISteamMatchmaking_SetLobbyMemberData(void* p, Id hall, const char* key, const char* value) {
    CHECK(p == &matchmaking && hall == host.hall && me == owner);
    CHECK(std::strcmp(key, "helpxdx.together.v1") == 0);
    metadata = value;
}
FLAT bool SteamAPI_ISteamMatchmaking_RequestLobbyData(void* p, Id room) {
    CHECK(p == &matchmaking);
    requested = room;
    return available;
}
FLAT const char* SteamAPI_ISteamMatchmaking_GetLobbyData(void* p, Id room, const char* key) {
    CHECK(p == &matchmaking && room == requested);
    CHECK(std::strcmp(key, "BinaryData") == 0);
    return data.c_str();
}
#undef FLAT

int main() {
    Steam steam;
    CHECK(!steam.connect() && steam.state() == Steam::State::NoUser);
    handle = 1;
    CHECK(!steam.connect() && steam.state() == Steam::State::NoIdentity);
    me = owner;
    CHECK(steam.connect() && !steam.now() && steam.party(host.hall) == host);
    utilsPtr = nullptr;
    CHECK(steam.connect() && !steam.now() && steam.write(host, encode(notice)));
    utilsPtr = &utils;
    now = 110;
    CHECK(steam.state() == Steam::State::Ready && getterCalls == 3);
    std::vector<unsigned char> memory(mhw::steamMatchmakingContext + 0x40);
    mhw::base = reinterpret_cast<mhw::Address>(memory.data());
    mhw::set(mhw::base, mhw::steamUserContext, mhw::base + 0x313D50);
    mhw::set(mhw::base, mhw::steamUtilsContext, mhw::base + 0x32B580);
    mhw::set(mhw::base, mhw::steamMatchmakingContext, mhw::base + 0x623860);
    CHECK(steam.connect() && subscriptions == 1);
    CHECK(contextCalls == 3 && getterCalls == 3);
    failClock = true;
    CHECK(!steam.now() && steam.party(host.hall) == host);
    CHECK(steam.write(host, encode(notice)));
    failClock = false;
    mhw::set<mhw::Address>(mhw::base, mhw::steamUserContext, 0);
    CHECK(steam.connect() && subscriptions == 1);
    CHECK(contextCalls == 5 && getterCalls == 4);
    // An alternative factory address and one failing context must not
    // block working interfaces or duplicate callback subscriptions.
    mhw::set(mhw::base, mhw::steamUserContext, mhw::base + 0x310000);
    CHECK(steam.connect() && contextCalls == 8 && getterCalls == 4);
    failContext = true;
    CHECK(steam.connect() && contextCalls == 11 && getterCalls == 5 && subscriptions == 1);
    CHECK(steam.now() == now && steam.party(host.hall) == host);
    CHECK(steam.write(host, encode(notice)));
    CHECK(!steam.read(host));

    for (Id who : {host.me + 1, host.me + 2}) {
        me = who;
        auto party = steam.party(host.hall);
        CHECK(party.me == who && party.owner == host.owner);
        CHECK(!steam.write(party, encode(notice)));
        const auto fromLeader = steam.read(party);
        CHECK(fromLeader && *fromLeader == notice && fromLeader->valid(party, now));
    }
    owner += 4;
    auto changed = steam.party(host.hall);
    CHECK(!steam.read(changed)->valid(changed, now));
    metadata[2] = '2';
    CHECK(!steam.read(changed) && steam.readResult() == Steam::ReadResult::Incompatible);
    metadata[2] = '1';
    failRead = true;
    CHECK(!steam.read(changed) && steam.readResult() == Steam::ReadResult::Fault);
    failRead = false;
    CHECK(steam.read(changed) && steam.readResult() == Steam::ReadResult::Ok);
    metadata += '!';
    CHECK(!steam.read(changed) && steam.readResult() == Steam::ReadResult::Malformed);
    metadata.assign(1000, '0');
    CHECK(!steam.read(changed));
    me = host.me;
    CHECK(!steam.write(host, encode(notice)));
    owner = me;
    CHECK(steam.write(host, {}) && metadata.empty());
    count = 0;
    CHECK(!steam.party(host.hall).valid());

    CHECK(steam.request(sos.room) && requested == sos.room);
    CHECK(!steam.roomFailed(sos.room));
    CHECK(!steam.fresh(sos.room));
    Update update{sos.room + 1, sos.room + 1, 1};
    listener->Run(&update);
    CHECK(!steam.fresh(sos.room));
    update.room = sos.room;
    update.member = host.me;
    listener->Run(&update);
    CHECK(!steam.fresh(sos.room));
    update.member = sos.room;
    listener->Run(&update, true, 0);
    CHECK(!steam.fresh(sos.room));
    listener->Run(&update);
    CHECK(steam.fresh(sos.room));
    steam.clearQuery();
    listener->Run(&update);
    CHECK(!steam.fresh(sos.room) && !steam.roomFailed(sos.room));
    CHECK(steam.request(sos.room));
    listener->Run(&update);
    CHECK(steam.fresh(sos.room));
    data = "room data";
    CHECK(steam.field(sos.room, "BinaryData") == data);
    data.assign(512, 'a');
    CHECK(steam.field(sos.room, "BinaryData").empty());
    update.success = 0;
    listener->Run(&update);
    CHECK(!steam.fresh(sos.room));
    CHECK(steam.roomFailed(sos.room) && !steam.roomFailed(sos.room + 1));
    CHECK(steam.request(sos.room) && !steam.roomFailed(sos.room));
    available = false;
    CHECK(!steam.request(sos.room));
    update.success = 1;
    listener->Run(&update);
    CHECK(!steam.fresh(sos.room));
    CHECK(!steam.request(0));
    std::printf("Passed %u Steam adapter checks\n", checks);
}
