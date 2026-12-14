#pragma once

#include "record.hpp"
#include "steam.hpp"
#include "version.hpp"

namespace together::mhw {
void log(const char* event, std::uint32_t code = 0) noexcept;
void fault(std::uint32_t code) noexcept;
bool running() noexcept;

using MainUpdate = void (*)(Address);
using ChatSend = void (*)(Address, const char*, int);
using JoinResult = bool (*)(Address, unsigned, unsigned);
using RecordForUi = Address (*)(Address, int);

void update();
void command(Command cmd);
void observeSelection(Address net, unsigned index);
Address validationRecord(Address ui, int index) noexcept;
bool inSession(Address net, unsigned slot) noexcept;
unsigned currentNumber(Address q) noexcept;
bool inTown() noexcept;
bool idle(Address net, Address q) noexcept;
bool standby(Address net, Address q, Hunt hunt) noexcept;
bool submit(Address net, Address q, Hunt hunt, const QuestRecord& record);
bool eligible(Address q, const QuestRecord& record);
bool requestFailed(Address net, Address q, Ms now);
bool requestPending() noexcept;
enum class Menu { None, Back, Wait };
struct MenuDetail {
    std::string_view name{};
    unsigned flags{};
    unsigned param{};
};
Menu menuState(Address manager, MenuDetail* detail = nullptr);
void requestBack() noexcept;
void cancelBack() noexcept;
unsigned backPulseCount() noexcept;
void keyboardUpdated(Address keyboard);

} // namespace together::mhw
