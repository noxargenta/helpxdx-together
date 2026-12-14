#include "record.hpp"

#include <algorithm>
#include <charconv>

namespace together {
namespace {
int digit(char c) noexcept {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

template<typename T>
T big(const std::uint8_t* at) noexcept {
    T n{};
    for (std::size_t i = 0; i < sizeof(T); ++i) n = T((n << 8) | at[i]);
    return n;
}

constexpr auto rowBytes = 32u + 8u + 2u + 2u + 2u + 1u;
constexpr auto questOffset = 1u + 4u * rowBytes;
constexpr auto flagsOffset = questOffset + 27u + 29u;
static_assert(flagsOffset + 8u == questSize);
}

std::optional<QuestRecord> parseRecord(std::string_view size, std::string_view binary) noexcept {
    if (size.empty() || size.size() > 3) return {};
    QuestRecord r{};
    auto n = std::from_chars(size.data(), size.data() + size.size(), r.size);
    if (n.ec != std::errc{} || n.ptr != size.data() + size.size() ||
        r.size != questSize || binary.size() != 4 * ((questSize + 2) / 3) ||
        !binary.ends_with("==")) return {};
    std::uint32_t accumulator{};
    std::size_t out{};
    int bits{};
    for (const char c : binary.substr(0, binary.size() - 2)) {
        int v = digit(c);
        if (v < 0) return {};
        accumulator = (accumulator << 6) | static_cast<unsigned>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            r.data[out++] = std::uint8_t(accumulator >> bits);
        }
    }
    if (out != questSize || (accumulator & 15)) return {};
    return r;
}

std::uint32_t QuestRecord::number() const noexcept {
    return big<std::uint32_t>(data.data() + questOffset);
}

Id QuestRecord::start() const noexcept {
    return big<Id>(data.data() + questOffset + 16);
}

unsigned QuestRecord::capacity() const noexcept {
    return data[flagsOffset + 4];
}

unsigned QuestRecord::members() const noexcept {
    unsigned used{};
    for (std::size_t i = 0; i < 4; ++i) {
        auto p = data.data() + 1 + rowBytes * i;
        if (big<Id>(p + 32) != 0 &&
            std::any_of(p, p + 32, [](auto byte) { return byte != 0; })) ++used;
    }
    return used;
}

Check QuestRecord::verify(Hunt expected) const noexcept {
    if (!expected.valid() || size != questSize || data[0] > 1 ||
        number() != expected.number || start() != expected.started ||
        big<Id>(data.data() + questOffset + 8) == 0 || !capacity() || capacity() > 4)
        return Check::Unavailable;
    // A valid lobby can still advertise its previous occupancy. Only the
    // actual join result decides whether there is a free slot.
    if (!members()) return Check::Unavailable;
    return Check::Ready;
}
} // namespace together
