#pragma once

// SHA-256 (FIPS 180-4) for tamper-evident journal hash chains, configuration fingerprints and
// snapshot digests. Dependency-free and deterministic across platforms.

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

#include <eigenbook/util/endian_codec.hpp>

namespace eigenbook {

using Hash256 = std::array<std::uint8_t, 32>;

namespace detail {

inline constexpr std::array<std::uint32_t, 64> kSha256RoundConstants = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u,
    0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu,
    0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu,
    0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
    0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
    0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u,
    0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u,
    0xc67178f2u,
};

} // namespace detail

class Sha256 {
public:
    constexpr void update(std::span<const std::byte> bytes) noexcept {
        totalBytes += bytes.size();
        while (!bytes.empty()) {
            const std::size_t space = block.size() - buffered;
            const std::size_t take = bytes.size() < space ? bytes.size() : space;
            for (std::size_t i = 0; i < take; ++i) {
                block[buffered + i] = bytes[i];
            }
            buffered += take;
            bytes = bytes.subspan(take);
            if (buffered == block.size()) {
                compress(block.data());
                buffered = 0;
            }
        }
    }

    [[nodiscard]] constexpr Hash256 finalize() const noexcept {
        // Work on a copy so finalize() leaves the hasher inspectable without mutating it.
        Sha256 copy = *this;
        const std::uint64_t bitLength = copy.totalBytes * 8u;
        const std::byte padStart{0x80};
        copy.update(std::span<const std::byte>(&padStart, 1));
        const std::byte zero{0x00};
        while (copy.buffered != 56) {
            copy.update(std::span<const std::byte>(&zero, 1));
        }
        std::array<std::byte, 8> lenBytes{};
        storeBe64(lenBytes.data(), bitLength);
        copy.update(lenBytes);

        std::array<std::byte, 32> raw{};
        for (std::size_t i = 0; i < copy.state.size(); ++i) {
            storeBe32(raw.data() + i * 4, copy.state[i]);
        }
        Hash256 out{};
        for (std::size_t i = 0; i < out.size(); ++i) {
            out[i] = std::to_integer<std::uint8_t>(raw[i]);
        }
        return out;
    }

private:
    constexpr void compress(const std::byte* chunk) noexcept {
        std::array<std::uint32_t, 64> w{};
        for (std::size_t i = 0; i < 16; ++i) {
            w[i] = loadBe32(chunk + i * 4);
        }
        for (std::size_t i = 16; i < 64; ++i) {
            const std::uint32_t s0 = std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^
                                     (w[i - 15] >> 3);
            const std::uint32_t s1 = std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^
                                     (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }

        std::uint32_t a = state[0];
        std::uint32_t b = state[1];
        std::uint32_t c = state[2];
        std::uint32_t d = state[3];
        std::uint32_t e = state[4];
        std::uint32_t f = state[5];
        std::uint32_t g = state[6];
        std::uint32_t h = state[7];

        for (std::size_t i = 0; i < 64; ++i) {
            const std::uint32_t s1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
            const std::uint32_t ch = (e & f) ^ ((~e) & g);
            const std::uint32_t temp1 = h + s1 + ch + detail::kSha256RoundConstants[i] + w[i];
            const std::uint32_t s0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
            const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t temp2 = s0 + maj;

            h = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }

        state[0] += a;
        state[1] += b;
        state[2] += c;
        state[3] += d;
        state[4] += e;
        state[5] += f;
        state[6] += g;
        state[7] += h;
    }

    std::array<std::uint32_t, 8> state = {0x6a09e667u,
                                          0xbb67ae85u,
                                          0x3c6ef372u,
                                          0xa54ff53au,
                                          0x510e527fu,
                                          0x9b05688cu,
                                          0x1f83d9abu,
                                          0x5be0cd19u};
    std::array<std::byte, 64> block{};
    std::size_t buffered{0};
    std::uint64_t totalBytes{0};
};

[[nodiscard]] constexpr Hash256 sha256(const std::span<const std::byte> bytes) noexcept {
    Sha256 hasher;
    hasher.update(bytes);
    return hasher.finalize();
}

} // namespace eigenbook
