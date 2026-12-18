//
// PlatformFile: append, positioned read/write, sync, truncate and atomic rename.
//

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

#include <gtest/gtest.h>

#include <eigenbook/platform/file_io.hpp>

namespace eigenbook::platform {

namespace {

class TempDir {
public:
    explicit TempDir(const std::string_view tag) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
               ("eigenbook_file_io_" + std::string(tag) + "_" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }

    std::filesystem::path path;
};

std::span<const std::byte> asBytes(const std::string_view s) {
    return std::as_bytes(std::span<const char>(s.data(), s.size()));
}

} // namespace

TEST(PlatformFile, MissingReadReturnsNotFound) {
    TempDir dir("missing");
    const auto opened = PlatformFile::open(dir.path / "nope.bin", FileOpenMode::READ_ONLY);
    ASSERT_FALSE(opened.has_value());
    EXPECT_EQ(opened.error(), FileError::NOT_FOUND);
}

TEST(PlatformFile, AppendReadTruncateAndSync) {
    TempDir dir("rw");
    const auto filePath = dir.path / "log.bin";
    auto file = PlatformFile::open(filePath, FileOpenMode::APPEND_CREATE);
    ASSERT_TRUE(file.has_value());
    ASSERT_TRUE(file->append(asBytes("hello ")));
    ASSERT_TRUE(file->append(asBytes("world")));
    ASSERT_TRUE(file->sync());

    const auto sz = file->size();
    ASSERT_TRUE(sz.has_value());
    EXPECT_EQ(*sz, 11u);

    std::array<std::byte, 11> buf{};
    ASSERT_TRUE(file->readExactAt(0, buf));
    EXPECT_EQ(std::string_view(reinterpret_cast<const char*>(buf.data()), buf.size()),
              "hello world");

    ASSERT_TRUE(file->writeAt(6, asBytes("WORLD")));
    ASSERT_TRUE(file->readExactAt(0, buf));
    EXPECT_EQ(std::string_view(reinterpret_cast<const char*>(buf.data()), buf.size()),
              "hello WORLD");

    ASSERT_TRUE(file->truncate(5));
    EXPECT_EQ(file->size().value_or(0), 5u);
    const auto eofRead = file->readAt(5, buf);
    ASSERT_TRUE(eofRead.has_value());
    EXPECT_EQ(*eofRead, 0u);
    EXPECT_FALSE(file->readExactAt(0, buf).has_value());

    PlatformFile moved = std::move(*file);
    EXPECT_FALSE(file->isOpen());
    EXPECT_TRUE(moved.isOpen());
    moved.close();
    EXPECT_FALSE(moved.isOpen());
}

TEST(PlatformFile, AtomicRenameReplacesDestination) {
    TempDir dir("rename");
    const auto target = dir.path / "snap.bin";
    const auto staging = dir.path / "snap.tmp";

    {
        auto f = PlatformFile::open(target, FileOpenMode::WRITE_TRUNCATE);
        ASSERT_TRUE(f.has_value());
        ASSERT_TRUE(f->append(asBytes("old")));
        ASSERT_TRUE(f->sync());
    }
    {
        auto f = PlatformFile::open(staging, FileOpenMode::WRITE_TRUNCATE);
        ASSERT_TRUE(f.has_value());
        ASSERT_TRUE(f->append(asBytes("new-data")));
        ASSERT_TRUE(f->sync());
    }

    ASSERT_TRUE(atomicRename(staging, target));
    ASSERT_TRUE(syncDirectory(dir.path));
    EXPECT_FALSE(std::filesystem::exists(staging));

    auto verify = PlatformFile::open(target, FileOpenMode::READ_ONLY);
    ASSERT_TRUE(verify.has_value());
    EXPECT_EQ(verify->size().value_or(0), 8u);
    std::array<std::byte, 8> buf{};
    ASSERT_TRUE(verify->readExactAt(0, buf));
    EXPECT_EQ(std::string_view(reinterpret_cast<const char*>(buf.data()), buf.size()), "new-data");
}

} // namespace eigenbook::platform
