//
// RFC 3720 CRC32C, FIPS 180-4 SHA-256 and endian codec verification.
//

#include <array>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include <eigenbook/util/crc32c.hpp>
#include <eigenbook/util/endian_codec.hpp>
#include <eigenbook/util/sha256.hpp>

namespace eigenbook {

namespace {

std::span<const std::byte> asBytes(const std::string_view s) {
    return std::as_bytes(std::span<const char>(s.data(), s.size()));
}

std::string toHex(const Hash256& digest) {
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (const std::uint8_t byte : digest) {
        out << std::setw(2) << static_cast<unsigned>(byte);
    }
    return out.str();
}

} // namespace

TEST(EndianCodec, RoundTripsLittleAndBigEndianValues) {
    std::array<std::byte, 16> buf{};
    // Intentionally use an unaligned offset inside the buffer.
    storeLe16(buf.data() + 1, 0x1234u);
    EXPECT_EQ(std::to_integer<unsigned>(buf[1]), 0x34u);
    EXPECT_EQ(std::to_integer<unsigned>(buf[2]), 0x12u);
    EXPECT_EQ(loadLe16(buf.data() + 1), 0x1234u);

    storeLe32(buf.data() + 3, 0x89ABCDEFu);
    EXPECT_EQ(std::to_integer<unsigned>(buf[3]), 0xEFu);
    EXPECT_EQ(std::to_integer<unsigned>(buf[6]), 0x89u);
    EXPECT_EQ(loadLe32(buf.data() + 3), 0x89ABCDEFu);

    storeLe64(buf.data() + 5, 0x0123456789ABCDEFULL);
    EXPECT_EQ(std::to_integer<unsigned>(buf[5]), 0xEFu);
    EXPECT_EQ(std::to_integer<unsigned>(buf[12]), 0x01u);
    EXPECT_EQ(loadLe64(buf.data() + 5), 0x0123456789ABCDEFULL);

    storeBe32(buf.data() + 1, 0xDEADBEEFu);
    EXPECT_EQ(std::to_integer<unsigned>(buf[1]), 0xDEu);
    EXPECT_EQ(std::to_integer<unsigned>(buf[4]), 0xEFu);
    EXPECT_EQ(loadBe32(buf.data() + 1), 0xDEADBEEFu);

    storeBe64(buf.data() + 3, 0xFEDCBA9876543210ULL);
    EXPECT_EQ(std::to_integer<unsigned>(buf[3]), 0xFEu);
    EXPECT_EQ(std::to_integer<unsigned>(buf[10]), 0x10u);
    EXPECT_EQ(loadBe32(buf.data() + 3), 0xFEDCBA98u);
    EXPECT_EQ(loadBe32(buf.data() + 7), 0x76543210u);
}

TEST(Crc32c, MatchesRfc3720Vectors) {
    EXPECT_EQ(crc32c({}), 0x00000000u);
    EXPECT_EQ(crc32c(asBytes("123456789")), 0xE3069283u);

    std::array<std::byte, 32> zeros{};
    EXPECT_EQ(crc32c(zeros), 0x8A9136AAu);

    std::array<std::byte, 32> ones{};
    ones.fill(std::byte{0xFF});
    EXPECT_EQ(crc32c(ones), 0x62A8AB43u);

    std::array<std::byte, 32> ascending{};
    std::array<std::byte, 32> descending{};
    for (std::size_t i = 0; i < 32; ++i) {
        ascending[i] = static_cast<std::byte>(i);
        descending[i] = static_cast<std::byte>(31 - i);
    }
    EXPECT_EQ(crc32c(ascending), 0x46DD794Eu);
    EXPECT_EQ(crc32c(descending), 0x113FDB5Cu);
}

TEST(Crc32c, IncrementalMatchesOneShotAndDetectsSingleBitFlip) {
    const std::string text = "Eigenbook-journal-integrity-check";
    const std::uint32_t expected = crc32c(asBytes(text));

    Crc32c hasher;
    for (std::size_t i = 0; i < text.size(); i += 5) {
        const std::size_t len = std::min<std::size_t>(5, text.size() - i);
        hasher.update(asBytes(std::string_view(text).substr(i, len)));
    }
    EXPECT_EQ(hasher.finalize(), expected);

    std::string flipped = text;
    flipped[13] = static_cast<char>(flipped[13] ^ 0x01);
    EXPECT_NE(crc32c(asBytes(flipped)), expected);
}

TEST(Sha256, MatchesFips180_4Vectors) {
    EXPECT_EQ(toHex(sha256({})),
              "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    EXPECT_EQ(toHex(sha256(asBytes("abc"))),
              "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    EXPECT_EQ(toHex(sha256(asBytes("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"))),
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
}

TEST(Sha256, MatchesOneMillionACharsAndIncrementalUpdates) {
    const std::string chunk(1000, 'a');
    Sha256 hasher;
    for (int i = 0; i < 1000; ++i) {
        hasher.update(asBytes(chunk));
    }
    EXPECT_EQ(toHex(hasher.finalize()),
              "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");

    // Incremental across odd chunk sizes must match one-shot.
    const std::string payload = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    ASSERT_EQ(payload.size(), 56u);
    Sha256 split;
    split.update(asBytes(payload).subspan(0, 7));
    split.update(asBytes(payload).subspan(7, 40));
    // Calling finalize() must not disturb subsequent updates.
    EXPECT_NE(split.finalize(), sha256(asBytes(payload)));
    split.update(asBytes(payload).subspan(47));
    EXPECT_EQ(split.finalize(), sha256(asBytes(payload)));
}

} // namespace eigenbook
