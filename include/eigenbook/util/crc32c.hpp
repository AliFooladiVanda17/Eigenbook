#pragma once

// CRC32C (Castagnoli, reflected polynomial 0x82F63B78, RFC 3720) for fast corruption detection
// in journal and snapshot records.

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace eigenbook {

namespace detail {

[[nodiscard]] consteval std::array<std::uint32_t, 256> makeCrc32cTable() noexcept {
    constexpr std::uint32_t kPolynomial = 0x82F63B78u;
    std::array<std::uint32_t, 256> table{};
    for (std::uint32_t i = 0; i < 256; ++i) {
        std::uint32_t c = i;
        for (int bit = 0; bit < 8; ++bit) {
            c = (c & 1u) != 0 ? ((c >> 1) ^ kPolynomial) : (c >> 1);
        }
        table[i] = c;
    }
    return table;
}

inline constexpr std::array<std::uint32_t, 256> kCrc32cTable = makeCrc32cTable();

} // namespace detail

class Crc32c {
public:
    constexpr void update(const std::span<const std::byte> bytes) noexcept {
        std::uint32_t c = state;
        for (const std::byte b : bytes) {
            const auto idx =
                static_cast<std::size_t>((c ^ std::to_integer<std::uint32_t>(b)) & 0xFFu);
            c = (c >> 8) ^ detail::kCrc32cTable[idx];
        }
        state = c;
    }

    [[nodiscard]] constexpr std::uint32_t finalize() const noexcept { return ~state; }

private:
    std::uint32_t state{0xFFFFFFFFu};
};

[[nodiscard]] constexpr std::uint32_t crc32c(const std::span<const std::byte> bytes) noexcept {
    Crc32c hasher;
    hasher.update(bytes);
    return hasher.finalize();
}

} // namespace eigenbook
