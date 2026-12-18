#pragma once

// Minimal OS file I/O for append-only journals and atomic snapshots.
//
// Isolated inside Eigenbook::platform so the matching engine headers stay free of OS headers.
// Errors are returned as values (std::expected), never thrown.

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>

namespace eigenbook::platform {

enum class FileError : std::uint8_t {
    NOT_FOUND,
    ACCESS_DENIED,
    ALREADY_EXISTS,
    INVALID_ARGUMENT,
    IO_ERROR,
};

enum class FileOpenMode : std::uint8_t {
    READ_ONLY,         // fails if the file does not exist
    READ_WRITE_CREATE, // opens or creates for read/write without truncating
    APPEND_CREATE,     // opens or creates for read/write; append() writes at EOF
    WRITE_TRUNCATE,    // creates or truncates to zero length for write/read
};

class PlatformFile {
public:
    PlatformFile() noexcept = default;
    ~PlatformFile() noexcept;

    PlatformFile(const PlatformFile&) = delete;
    PlatformFile& operator=(const PlatformFile&) = delete;
    PlatformFile(PlatformFile&& other) noexcept;
    PlatformFile& operator=(PlatformFile&& other) noexcept;

    [[nodiscard]] static std::expected<PlatformFile, FileError>
    open(const std::filesystem::path& path, FileOpenMode mode) noexcept;

    [[nodiscard]] bool isOpen() const noexcept { return handle != kInvalidHandle; }

    void close() noexcept;

    // Reads up to out.size() bytes starting at offset; returns the byte count read (0 at EOF).
    [[nodiscard]] std::expected<std::size_t, FileError>
    readAt(std::uint64_t offset, std::span<std::byte> out) const noexcept;

    // Reads exactly out.size() bytes starting at offset, or IO_ERROR on short read / EOF.
    [[nodiscard]] std::expected<void, FileError>
    readExactAt(std::uint64_t offset, std::span<std::byte> out) const noexcept {
        std::size_t done = 0;
        while (done < out.size()) {
            const auto n = readAt(offset + done, out.subspan(done));
            if (!n) {
                return std::unexpected(n.error());
            }
            if (*n == 0) {
                return std::unexpected(FileError::IO_ERROR);
            }
            done += *n;
        }
        return {};
    }

    // Writes all bytes at the end of the file (handles short writes).
    [[nodiscard]] std::expected<void, FileError> append(std::span<const std::byte> data) noexcept;

    // Writes all bytes starting at offset (handles short writes).
    [[nodiscard]] std::expected<void, FileError> writeAt(std::uint64_t offset,
                                                         std::span<const std::byte> data) noexcept;

    // Flushes file data and metadata to durable storage (FlushFileBuffers / fsync).
    [[nodiscard]] std::expected<void, FileError> sync() noexcept;

    // Resizes the file to newSize bytes (used for safe torn-tail truncation).
    [[nodiscard]] std::expected<void, FileError> truncate(std::uint64_t newSize) noexcept;

    [[nodiscard]] std::expected<std::uint64_t, FileError> size() const noexcept;

private:
    static constexpr std::uintptr_t kInvalidHandle = ~std::uintptr_t{0};

    explicit PlatformFile(const std::uintptr_t rawHandle) noexcept : handle(rawHandle) {}

    std::uintptr_t handle{kInvalidHandle};
};

// Replaces `to` with `from` atomically (MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH /
// rename(2)).
[[nodiscard]] std::expected<void, FileError> atomicRename(const std::filesystem::path& from,
                                                          const std::filesystem::path& to) noexcept;

// Flushes directory metadata after a rename or file creation. On Windows NTFS this is a no-op
// because MOVEFILE_WRITE_THROUGH already flushes the directory change through the OS journal.
[[nodiscard]] std::expected<void, FileError>
syncDirectory(const std::filesystem::path& dir) noexcept;

} // namespace eigenbook::platform
