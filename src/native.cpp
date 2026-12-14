#include "game.hpp"

#include <array>
#include <atomic>

namespace together::mhw {
namespace {
using Byte = std::uint8_t;
using Toggle = void (*)(Address, bool);
using JoinCallback = void (*)(void*, bool, Byte);
using Subscribe = bool (*)(Address, void*, JoinCallback);

struct Selection {
    // Only used synchronously by the read-only uGUIQuestSelect eligibility routines.
    alignas(16) std::array<Byte, 0x126D0> ui{};
    alignas(16) std::array<Byte, 0x190> decoded{};
    alignas(16) std::array<Byte, 0x50> investigation{};
    alignas(16) std::array<Byte, 0x30> expedition{};
    Address def{};
    int category{};
    bool reading{};
    Address screen() const { return reinterpret_cast<Address>(ui.data()); }
    Address data() const { return reinterpret_cast<Address>(decoded.data()); }
};
Selection row;

struct Pending {
    std::atomic<int> outcome{};
    Address net{};
    Address q{};
    Hunt hunt{};
    Ms time{};
} pending;

void joined(void* context, bool accepted, Byte) {
    if (context == &pending) pending.outcome.store(accepted ? 1 : -1);
}

void release(Address net) {
    if (pending.net && net == pending.net)
        fn<Subscribe>(removeCallback)(net, &pending, &joined);
    pending.net = 0;
    pending.q = 0;
    pending.hunt = {};
    pending.outcome.store(0);
}

bool checkSelection(Address q, const QuestRecord& record) {
    const auto screen = row.screen();
    const auto data = row.data();
    const auto number = record.number();
    const auto type = fn<int (*)(std::uint32_t, int)>(questCategory)(number, 0);
    if (type < 0 || type > 12) {
        log("eligibility - unknown category", static_cast<unsigned>(type));
        return false;
    }
    if ((type == 2 && !features.investigations) ||
        ((type == 4 || type == 9) && !features.special) ||
        (type == 9 && !features.expeditions)) {
        log("eligibility - optional quest interface unavailable", static_cast<unsigned>(type));
        return false;
    }
    row.category = type;
    row.ui.fill(0);
    row.decoded.fill(0);
    fn<Address (*)(Address)>(initRecord)(data);
    fn<void (*)(Address, const QuestRecord*)>(unpackRecord)(data, &record);
    if (at<std::uint32_t>(data, 0x110) != number || at<Id>(data, 0x120) != record.start() ||
        at<Byte>(data, 0x17C) != record.capacity()) {
        log("eligibility - native record mismatch");
        return false;
    }
    set(screen, 0x2914, 1);
    set(screen, 0x2918, 1);
    set(screen, 0x291C, 2);
    set(screen, 0x2920, type);
    set(screen, 0x292C, number);
    set(screen, 0x2944, 0x2CA);
    set(screen, 0x2990, data);
    set(screen, 0x33C0, number);
    set(screen, 0x35B0, -1);
    using CheckQuest = int (*)(Address, unsigned, int, Address, Address, std::uint16_t, int);
    std::uint16_t rank = 0;
    Address investigation = 0;
    row.def = 0;
    if (type == 2) {
        // The game stores an investigation as 30000 + its two-digit index.
        if (number < 30000 || number >= 30100 ||
            !fn<Address (*)(Address, unsigned)>(getDefinition)(q, 30000)) {
            log("eligibility - investigation definition unavailable");
            return false;
        }
        investigation = reinterpret_cast<Address>(row.investigation.data());
        fn<Address (*)(Address)>(investigationInit)(investigation);
        if (!fn<bool (*)(Address, int, Address)>(investigationFill)(screen, 0, investigation) ||
            at<std::uint32_t>(investigation, 8) != number) {
            log("eligibility - investigation record mismatch");
            return false;
        }
    } else {
        if (type != 4 && type != 9) {
            row.def = fn<Address (*)(Address, unsigned)>(getDefinition)(q, number);
            if (!row.def || at<std::uint32_t>(row.def, 0x30) != number) {
                log("eligibility - local quest definition unavailable", number);
                return false;
            }
        }
        rank = fn<std::uint16_t (*)(unsigned)>(questRank)(number);
        set(screen, 0x3418, rank);
    }
    int err = fn<CheckQuest>(canJoin)(screen, number, 0, row.def, investigation, rank, 0);
    if (err) {
        log("native quest eligibility rejected", static_cast<unsigned>(err));
        return false;
    }
    return true;
}

bool selectQuest(Address q, unsigned number) {
    if (row.category == 2) {
        const auto questId = fn<int (*)(unsigned)>(investigationId)(number);
        fn<void (*)(Address, int, void*, bool)>(investigationAccept)(
            q, questId, row.investigation.data(), false);
    } else if (row.category == 4 || row.category == 9) {
        if (row.category == 9) {
            const auto e = reinterpret_cast<Address>(row.expedition.data());
            row.expedition.fill(0);
            set(e, 0, base + 0x32257E0);
            set(e, 0x1C, -1);
            row.reading = true;
            auto ok = fn<bool (*)(Address, int, Address)>(expeditionFill)(row.screen(), 0, e);
            row.reading = false;
            if (!ok) return false;
        }
        fn<void (*)(Address, unsigned)>(specialAccept)(q, number);
        if (row.category == 9) {
            const auto e = reinterpret_cast<Address>(row.expedition.data());
            fn<void (*)(Address, Address)>(expeditionAssign)(q + 0x13150, e);
            set<Byte>(q, 0x2A384, at<Byte>(e, 0xC) ? 3 : (at<Byte>(e, 0xB) ? 2 : 1));
        }
        set(q, 0xAE80, fn<int (*)(unsigned)>(questMap)(number));
    } else {
        fn<void (*)(Address, unsigned, bool)>(accept)(q, number, false);
    }
    return at<unsigned>(q, 0x54) == 1 && currentNumber(q) == number;
}
}

Address validationRecord(Address ui, int index) noexcept {
    return ui == row.screen() && index == 0 && row.reading ? row.data() : 0;
}

bool inSession(Address net, unsigned slot) noexcept {
    return net && fn<bool (*)(Address, unsigned)>(online)(net, slot);
}

unsigned currentNumber(Address q) noexcept {
    const auto number = at<int>(q, 0x4C);
    return number == -1 ? at<unsigned>(q, 0xAE8C) : static_cast<unsigned>(number);
}

bool inTown() noexcept {
    const auto currentArea = singleton(area);
    if (!currentArea) return false;
    switch (at<unsigned>(currentArea, 0xD328)) {
    case 301: case 302: case 303: case 305: case 306:
    case 501: case 502: case 503: case 506: return true;
    default: return false;
    }
}

bool idle(Address net, Address q) noexcept {
    return inTown() && net && q && inSession(net, 1) && !inSession(net, 0) &&
        at<int>(q, 0x54) == 0 && at<int>(q, 0x4C) == -1 &&
        at<int>(q, 0x12FF0) == -1 && at<int>(q, 0xAE8C) == -1 && !at<Byte>(q, 0xAE3B) &&
        at<int>(net, 0x53388) == -1 && !pending.net;
}

bool standby(Address net, Address q, Hunt hunt) noexcept {
    return net && q && hunt.valid() && at<unsigned>(q, 0x54) == 1 &&
        currentNumber(q) == hunt.number && inSession(net, 0) &&
        at<Id>(net, 0x53748) == hunt.room && at<Byte>(net, 0x549D5) &&
        fn<Byte (*)(Address)>(approval)(q) == 2 && at<int>(net, 0x583798) == 1;
}

bool eligible(Address q, const QuestRecord& record) {
    row.reading = true;
    const auto result = checkSelection(q, record);
    row.reading = false;
    return result;
}

bool submit(Address net, Address q, Hunt hunt, const QuestRecord& record, const Resident& resident) {
    if (!idle(net, q) || record.verify(hunt) != Check::Ready || !eligible(q, record) ||
        !idle(net, q) || menuState(singleton(gui), nullptr, &resident) != Menu::None) return false;
    pending.outcome.store(0);
    if (!fn<Subscribe>(onJoined)(net, &pending, &joined)) {
        log("native join listeners busy");
        return false;
    }
    pending.net = net;
    pending.q = q;
    pending.hunt = hunt;
    pending.time = tickMs();
    if (!selectQuest(q, hunt.number)) {
        release(net);
        log("native selection did not enter standby");
        return false;
    }

    // Same SOS state and by-ID request as the nonzero room branch at 0x1B032C1.
    set<Byte>(net, 0x5837A2, 1);
    fn<Toggle>(markRescue)(net, true);
    const bool queued = fn<bool (*)(Address, unsigned, Id, bool)>(joinRoom)(net, 0, hunt.room, true);
    if (!queued) {
        release(net);
        fn<Toggle>(markRescue)(net, false);
        set<Byte>(net, 0x5837A2, 0);
        fn<void (*)(Address)>(abortRequest)(q);
        log("native join not queued");
        return false;
    }
    set<Byte>(net, 0x5837C9, 1);
    fn<void (*)(Address)>(afterRequest)(q);
    log("native SOS join queued");
    return true;
}

bool requestPending() noexcept { return pending.net != 0; }

bool requestFailed(Address net, Address q, Ms now) {
    if (!pending.net) return false;
    if (pending.net != net || pending.q != q || !inSession(net, 1) ||
        at<unsigned>(q, 0x54) != 1 || currentNumber(q) != pending.hunt.number) {
        release(net);
        return true;
    }
    if (standby(net, q, pending.hunt)) {
        release(net);
        return false;
    }
    const bool inQuestRoom = inSession(net, 0);
    const bool sameRoom = inQuestRoom && at<Id>(net, 0x53748) == pending.hunt.room;
    if (inQuestRoom && !sameRoom) {
        release(net);
        return true;
    }
    const bool denied = sameRoom && (fn<Byte (*)(Address)>(approval)(q) == 0 ||
        (at<int>(net, 0x583798) == 0 && !fn<bool (*)(Address)>(localOwnsQuest)(net)));
    if (denied || (pending.outcome.load() < 0 && !inQuestRoom)) {
        release(net);
        fn<void (*)(Address)>(abortRequest)(q);
        log("native SOS join rejected");
        return true;
    }
    if (now - pending.time >= 15000) {
        // Only roll back a finished, disconnected request we can still identify.
        // A live approval or another quest is left entirely under game control.
        const bool abandoned = !inQuestRoom && at<int>(net, 0x53388) == -1 &&
            at<Id>(net, 0x53758) == pending.hunt.room && at<Byte>(net, 0x549D5) && inTown();
        release(net);
        if (abandoned) fn<void (*)(Address)>(abortRequest)(q);
        log("native SOS status timed out");
        return true;
    }
    return false;
}

} // namespace together::mhw
