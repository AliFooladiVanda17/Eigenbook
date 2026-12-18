// File I/O and durable flush implementation on Windows.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <limits>
#include <span>

#include <windows.h>

#include <eigenbook/platform/file_io.hpp>

namespace eigenbook::platform {

namespace {

FileError mapWinError(const DWORD err) noexcept {
    switch (err) {
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
            return FileError::NOT_FOUND;
        case ERROR_ACCESS_DENIED:
        case ERROR_SHARING_VIOLATION:
            return FileError::ACCESS_DENIED;
        case ERROR_ALREADY_EXISTS:
        case ERROR_FILE_EXISTS:
            return FileError::ALREADY_EXISTS;
        case ERROR_INVALID_PARAMETER:
        case ERROR_INVALID_NAME:
            return FileError::INVALID_ARGUMENT;
        default:
            return FileError::IO_ERROR;
    }
}

HANDLE toWinHandle(const std::uintptr_t raw) noexcept {
    return reinterpret_cast<HANDLE>(raw);
}

std::uintptr_t fromWinHandle(const HANDLE h) noexcept {
    return reinterpret_cast<std::uintptr_t>(h);
}

bool seekTo(const HANDLE h, const std::uint64_t offset, const DWORD method) noexcept {
    LARGE_INTEGER li{};
    li.QuadPart = static_cast<LONGLONG>(offset);
    return SetFilePointerEx(h, li, nullptr, method) != 0;
}

} // namespace

PlatformFile::~PlatformFile() noexcept {
    close();
}

PlatformFile::PlatformFile(PlatformFile&& other) noexcept : handle(other.handle) {
    other.handle = kInvalidHandle;
}

PlatformFile& PlatformFile::operator=(PlatformFile&& other) noexcept {
    if (this != &other) {
        close();
        handle = other.handle;
        other.handle = kInvalidHandle;
    }
    return *this;
}

std::expected<PlatformFile, FileError> PlatformFile::open(const std::filesystem::path& path,
                                                          const FileOpenMode mode) noexcept {
    DWORD access = 0;
    DWORD creation = 0;
    const DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE;
    switch (mode) {
        case FileOpenMode::READ_ONLY:
            access = GENERIC_READ;
            creation = OPEN_EXISTING;
            break;
        case FileOpenMode::READ_WRITE_CREATE:
        case FileOpenMode::APPEND_CREATE:
            access = GENERIC_READ | GENERIC_WRITE;
            creation = OPEN_ALWAYS;
            break;
        case FileOpenMode::WRITE_TRUNCATE:
            access = GENERIC_READ | GENERIC_WRITE;
            creation = CREATE_ALWAYS;
            break;
        default:
            return std::unexpected(FileError::INVALID_ARGUMENT);
    }

    const HANDLE h =
        CreateFileW(path.c_str(), access, share, nullptr, creation, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return std::unexpected(mapWinError(GetLastError()));
    }
    return PlatformFile(fromWinHandle(h));
}

void PlatformFile::close() noexcept {
    if (handle != kInvalidHandle) {
        CloseHandle(toWinHandle(handle));
        handle = kInvalidHandle;
    }
}

std::expected<std::size_t, FileError>
PlatformFile::readAt(const std::uint64_t offset, std::span<std::byte> out) const noexcept {
    if (!isOpen() || offset > static_cast<std::uint64_t>(std::numeric_limits<LONGLONG>::max())) {
        return std::unexpected(FileError::INVALID_ARGUMENT);
    }
    const HANDLE h = toWinHandle(handle);
    if (!seekTo(h, offset, FILE_BEGIN)) {
        return std::unexpected(mapWinError(GetLastError()));
    }
    std::size_t total = 0;
    while (total < out.size()) {
        const std::size_t remaining = out.size() - total;
        const DWORD chunk =
            static_cast<DWORD>(std::min<std::size_t>(remaining, std::numeric_limits<DWORD>::max()));
        DWORD got = 0;
        if (ReadFile(h, out.data() + total, chunk, &got, nullptr) == 0) {
            return std::unexpected(mapWinError(GetLastError()));
        }
        if (got == 0) {
            break;
        }
        total += got;
    }
    return total;
}

std::expected<void, FileError> PlatformFile::writeAt(const std::uint64_t offset,
                                                     std::span<const std::byte> data) noexcept {
    if (!isOpen() || offset > static_cast<std::uint64_t>(std::numeric_limits<LONGLONG>::max())) {
        return std::unexpected(FileError::INVALID_ARGUMENT);
    }
    const HANDLE h = toWinHandle(handle);
    if (!seekTo(h, offset, FILE_BEGIN)) {
        return std::unexpected(mapWinError(GetLastError()));
    }
    std::size_t total = 0;
    while (total < data.size()) {
        const std::size_t remaining = data.size() - total;
        const DWORD chunk =
            static_cast<DWORD>(std::min<std::size_t>(remaining, std::numeric_limits<DWORD>::max()));
        DWORD written = 0;
        if (WriteFile(h, data.data() + total, chunk, &written, nullptr) == 0 || written == 0) {
            return std::unexpected(mapWinError(GetLastError()));
        }
        total += written;
    }
    return {};
}

std::expected<void, FileError> PlatformFile::append(std::span<const std::byte> data) noexcept {
    if (!isOpen()) {
        return std::unexpected(FileError::INVALID_ARGUMENT);
    }
    const HANDLE h = toWinHandle(handle);
    if (!seekTo(h, 0, FILE_END)) {
        return std::unexpected(mapWinError(GetLastError()));
    }
    std::size_t total = 0;
    while (total < data.size()) {
        const std::size_t remaining = data.size() - total;
        const DWORD chunk =
            static_cast<DWORD>(std::min<std::size_t>(remaining, std::numeric_limits<DWORD>::max()));
        DWORD written = 0;
        if (WriteFile(h, data.data() + total, chunk, &written, nullptr) == 0 || written == 0) {
            return std::unexpected(mapWinError(GetLastError()));
        }
        total += written;
    }
    return {};
}

std::expected<void, FileError> PlatformFile::sync() noexcept {
    if (!isOpen()) {
        return std::unexpected(FileError::INVALID_ARGUMENT);
    }
    if (FlushFileBuffers(toWinHandle(handle)) == 0) {
        return std::unexpected(mapWinError(GetLastError()));
    }
    return {};
}

std::expected<void, FileError> PlatformFile::truncate(const std::uint64_t newSize) noexcept {
    if (!isOpen() || newSize > static_cast<std::uint64_t>(std::numeric_limits<LONGLONG>::max())) {
        return std::unexpected(FileError::INVALID_ARGUMENT);
    }
    const HANDLE h = toWinHandle(handle);
    if (!seekTo(h, newSize, FILE_BEGIN) || SetEndOfFile(h) == 0) {
        return std::unexpected(mapWinError(GetLastError()));
    }
    return {};
}

std::expected<std::uint64_t, FileError> PlatformFile::size() const noexcept {
    if (!isOpen()) {
        return std::unexpected(FileError::INVALID_ARGUMENT);
    }
    LARGE_INTEGER fileSize{};
    if (GetFileSizeEx(toWinHandle(handle), &fileSize) == 0) {
        return std::unexpected(mapWinError(GetLastError()));
    }
    return static_cast<std::uint64_t>(fileSize.QuadPart);
}

std::expected<void, FileError> atomicRename(const std::filesystem::path& from,
                                            const std::filesystem::path& to) noexcept {
    if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ==
        0) {
        return std::unexpected(mapWinError(GetLastError()));
    }
    return {};
}

std::expected<void, FileError> syncDirectory(const std::filesystem::path& /*dir*/) noexcept {
    return {};
}

} // namespace eigenbook::platform
