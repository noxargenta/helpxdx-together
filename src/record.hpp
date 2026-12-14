#pragma once

#include "together.hpp"

#include <cstddef>
#include <span>

namespace together {

inline constexpr std::size_t questSize = 253;
struct QuestRecord {
    alignas(8) std::array<std::uint8_t, 256> data{};
    std::uint32_t size{};
    std::uint32_t number() const noexcept;
    Id start() const noexcept;
    unsigned capacity() const noexcept;
    unsigned members() const noexcept;
    Check verify(Hunt expected) const noexcept;
};
static_assert(offsetof(QuestRecord, size) == 256);

// Decodes only the fixed-size cSessionBinaryQuest used by this build.
std::optional<QuestRecord> parseRecord(std::string_view size, std::string_view binary) noexcept;

} // namespace together
