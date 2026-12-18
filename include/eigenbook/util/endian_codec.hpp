#pragma once

// Alignment-safe, endian-independent fixed-width integer codecs for wire and journal records.

#include <cstddef>
#include <cstdint>

namespace eigenbook {

[[nodiscard]] constexpr std::uint16_t loadLe16(const std::byte* p) noexcept {
    return static_cast<std::uint16_t>(std::to_integer<std::uint32_t>(p[0]) |
                                      (std::to_integer<std::uint32_t>(p[1]) << 8));
}

[[nodiscard]] constexpr std::uint32_t loadLe32(const std::byte* p) noexcept {
    return std::to_integer<std::uint32_t>(p[0]) | (std::to_integer<std::uint32_t>(p[1]) << 8) |
           (std::to_integer<std::uint32_t>(p[2]) << 16) |
           (std::to_integer<std::uint32_t>(p[3]) << 24);
}

[[nodiscard]] constexpr std::uint64_t loadLe64(const std::byte* p) noexcept {
    return static_cast<std::uint64_t>(loadLe32(p)) |
           (static_cast<std::uint64_t>(loadLe32(p + 4)) << 32);
}

constexpr void storeLe16(std::byte* p, const std::uint16_t v) noexcept {
    p[0] = static_cast<std::byte>(v & 0xFFu);
    p[1] = static_cast<std::byte>((v >> 8) & 0xFFu);
}

constexpr void storeLe32(std::byte* p, const std::uint32_t v) noexcept {
    p[0] = static_cast<std::byte>(v & 0xFFu);
    p[1] = static_cast<std::byte>((v >> 8) & 0xFFu);
    p[2] = static_cast<std::byte>((v >> 16) & 0xFFu);
    p[3] = static_cast<std::byte>((v >> 24) & 0xFFu);
}

constexpr void storeLe64(std::byte* p, const std::uint64_t v) noexcept {
    storeLe32(p, static_cast<std::uint32_t>(v));
    storeLe32(p + 4, static_cast<std::uint32_t>(v >> 32));
}

[[nodiscard]] constexpr std::uint32_t loadBe32(const std::byte* p) noexcept {
    return (std::to_integer<std::uint32_t>(p[0]) << 24) |
           (std::to_integer<std::uint32_t>(p[1]) << 16) |
           (std::to_integer<std::uint32_t>(p[2]) << 8) | std::to_integer<std::uint32_t>(p[3]);
}

constexpr void storeBe32(std::byte* p, const std::uint32_t v) noexcept {
    p[0] = static_cast<std::byte>((v >> 24) & 0xFFu);
    p[1] = static_cast<std::byte>((v >> 16) & 0xFFu);
    p[2] = static_cast<std::byte>((v >> 8) & 0xFFu);
    p[3] = static_cast<std::byte>(v & 0xFFu);
}

constexpr void storeBe64(std::byte* p, const std::uint64_t v) noexcept {
    storeBe32(p, static_cast<std::uint32_t>(v >> 32));
    storeBe32(p + 4, static_cast<std::uint32_t>(v));
}

} // namespace eigenbook
