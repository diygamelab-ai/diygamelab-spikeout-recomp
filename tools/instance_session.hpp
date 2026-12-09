#pragma once

#include <cstdint>
#include <filesystem>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace tools {

// Keep the lock file in place. The OS releases the lock when the process exits,
// including after a crash. Unlinking the file could let another process lock a
// new file while a different process still holds the old one.
class InstanceLock {
public:
    explicit InstanceLock(const std::filesystem::path& path, std::error_code& error, std::uint64_t slot = 0) {
        error.clear();
#ifdef _WIN32
        handle_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle_ == INVALID_HANDLE_VALUE) {
            error = {static_cast<int>(GetLastError()), std::system_category()};
            return;
        }
        OVERLAPPED range{};
        range.Offset = static_cast<DWORD>(slot);
        range.OffsetHigh = static_cast<DWORD>(slot >> 32);
        if (LockFileEx(handle_, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &range)) return;
        const DWORD failure = GetLastError();
        error = failure == ERROR_LOCK_VIOLATION ? std::make_error_code(std::errc::device_or_resource_busy)
                                                : std::error_code(static_cast<int>(failure), std::system_category());
        CloseHandle(handle_);
        handle_ = INVALID_HANDLE_VALUE;
#else
        fd_ = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        if (fd_ < 0) {
            error = {errno, std::generic_category()};
            return;
        }
        if (slot == 0) {
            if (flock(fd_, LOCK_EX | LOCK_NB) == 0) return;
        } else {
            struct flock range{};
            range.l_type = F_WRLCK;
            range.l_whence = SEEK_SET;
            range.l_start = static_cast<off_t>(slot);
            range.l_len = 1;
            if (fcntl(fd_, F_SETLK, &range) == 0) return;
        }
        const int failure = errno;
        const bool busy = slot == 0 ? failure == EWOULDBLOCK : failure == EACCES || failure == EAGAIN;
        error = busy ? std::make_error_code(std::errc::device_or_resource_busy)
                     : std::error_code(failure, std::generic_category());
        close(fd_);
        fd_ = -1;
#endif
    }

    ~InstanceLock() {
#ifdef _WIN32
        if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
#else
        if (fd_ >= 0) close(fd_);
#endif
    }

    InstanceLock(const InstanceLock&) = delete;
    InstanceLock& operator=(const InstanceLock&) = delete;

private:
#ifdef _WIN32
    HANDLE handle_ = INVALID_HANDLE_VALUE;
#else
    int fd_ = -1;
#endif
};

} // namespace tools
