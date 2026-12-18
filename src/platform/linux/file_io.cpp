// File I/O and durable flush implementation on Linux.

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <limits>
#include <span>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <eigenbook/platform/file_io.hpp>

namespace eigenbook::platform {

namespace {

FileError mapErrno(const int err) noexcept {
    switch (err) {
        case ENOENT:
            return FileError::NOT_FOUND;
        case EACCES:
        case EPERM:
            return FileError::ACCESS_DENIED;
        case EEXIST:
            return FileError::ALREADY_EXISTS;
        case EINVAL:
            return FileError::INVALID_ARGUMENT;
        default:
            return FileError::IO_ERROR;
    }
}

int toFd(const std::uintptr_t raw) noexcept {
    return static_cast<int>(raw);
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
    int flags = O_CLOEXEC;
    switch (mode) {
        case FileOpenMode::READ_ONLY:
            flags |= O_RDONLY;
            break;
        case FileOpenMode::READ_WRITE_CREATE:
        case FileOpenMode::APPEND_CREATE:
            flags |= O_RDWR | O_CREAT;
            break;
        case FileOpenMode::WRITE_TRUNCATE:
            flags |= O_RDWR | O_CREAT | O_TRUNC;
            break;
        default:
            return std::unexpected(FileError::INVALID_ARGUMENT);
    }
    const int fd = ::open(path.c_str(), flags, 0644);
    if (fd < 0) {
        return std::unexpected(mapErrno(errno));
    }
    return PlatformFile(static_cast<std::uintptr_t>(fd));
}

void PlatformFile::close() noexcept {
    if (handle != kInvalidHandle) {
        ::close(toFd(handle));
        handle = kInvalidHandle;
    }
}

std::expected<std::size_t, FileError>
PlatformFile::readAt(const std::uint64_t offset, std::span<std::byte> out) const noexcept {
    if (!isOpen() || offset > static_cast<std::uint64_t>(std::numeric_limits<off_t>::max())) {
        return std::unexpected(FileError::INVALID_ARGUMENT);
    }
    const int fd = toFd(handle);
    std::size_t total = 0;
    while (total < out.size()) {
        const ssize_t got =
            ::pread(fd, out.data() + total, out.size() - total, static_cast<off_t>(offset + total));
        if (got < 0) {
            if (errno == EINTR) {
                continue;
            }
            return std::unexpected(mapErrno(errno));
        }
        if (got == 0) {
            break;
        }
        total += static_cast<std::size_t>(got);
    }
    return total;
}

std::expected<void, FileError> PlatformFile::writeAt(const std::uint64_t offset,
                                                     std::span<const std::byte> data) noexcept {
    if (!isOpen() || offset > static_cast<std::uint64_t>(std::numeric_limits<off_t>::max())) {
        return std::unexpected(FileError::INVALID_ARGUMENT);
    }
    const int fd = toFd(handle);
    std::size_t total = 0;
    while (total < data.size()) {
        const ssize_t written = ::pwrite(fd,
                                         data.data() + total,
                                         data.size() - total,
                                         static_cast<off_t>(offset + total));
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            return std::unexpected(mapErrno(errno));
        }
        total += static_cast<std::size_t>(written);
    }
    return {};
}

std::expected<void, FileError> PlatformFile::append(std::span<const std::byte> data) noexcept {
    if (!isOpen()) {
        return std::unexpected(FileError::INVALID_ARGUMENT);
    }
    const int fd = toFd(handle);
    const off_t end = ::lseek(fd, 0, SEEK_END);
    if (end < 0) {
        return std::unexpected(mapErrno(errno));
    }
    return writeAt(static_cast<std::uint64_t>(end), data);
}

std::expected<void, FileError> PlatformFile::sync() noexcept {
    if (!isOpen()) {
        return std::unexpected(FileError::INVALID_ARGUMENT);
    }
    while (::fsync(toFd(handle)) < 0) {
        if (errno != EINTR) {
            return std::unexpected(mapErrno(errno));
        }
    }
    return {};
}

std::expected<void, FileError> PlatformFile::truncate(const std::uint64_t newSize) noexcept {
    if (!isOpen() || newSize > static_cast<std::uint64_t>(std::numeric_limits<off_t>::max())) {
        return std::unexpected(FileError::INVALID_ARGUMENT);
    }
    while (::ftruncate(toFd(handle), static_cast<off_t>(newSize)) < 0) {
        if (errno != EINTR) {
            return std::unexpected(mapErrno(errno));
        }
    }
    return {};
}

std::expected<std::uint64_t, FileError> PlatformFile::size() const noexcept {
    if (!isOpen()) {
        return std::unexpected(FileError::INVALID_ARGUMENT);
    }
    struct stat st{};
    if (::fstat(toFd(handle), &st) < 0) {
        return std::unexpected(mapErrno(errno));
    }
    return static_cast<std::uint64_t>(st.st_size);
}

std::expected<void, FileError> atomicRename(const std::filesystem::path& from,
                                            const std::filesystem::path& to) noexcept {
    if (::rename(from.c_str(), to.c_str()) < 0) {
        return std::unexpected(mapErrno(errno));
    }
    return {};
}

std::expected<void, FileError> syncDirectory(const std::filesystem::path& dir) noexcept {
    const int fd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) {
        return std::unexpected(mapErrno(errno));
    }
    int rc = 0;
    do {
        rc = ::fsync(fd);
    } while (rc < 0 && errno == EINTR);
    const int saved = errno;
    ::close(fd);
    if (rc < 0) {
        return std::unexpected(mapErrno(saved));
    }
    return {};
}

} // namespace eigenbook::platform
