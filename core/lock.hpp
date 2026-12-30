// SPDX-License-Identifier: GPL-3.0-only
// One tunnel reader at a time, across apps. The lock is the file every myNBT-based reader takes
// (/fs/ram3/boost-and-torque-reader.lock: Boost and torque, Fault memory, the F10 dashboard), so this app never
// talks on the tunnel while one of them does. It is an fcntl lock, which the system drops when the process dies:
// unlike nbt-aacp's old pid-file lock, a crashed reader cannot keep the tunnel blocked until a reboot.
// Another reader can hold it for 20 s or more after its page closed (myNBT 02ebbf5c), so the page retries.
#ifndef NBT_DASH_CORE_LOCK_HPP
#define NBT_DASH_CORE_LOCK_HPP

#include <fcntl.h>
#include <string.h>
#include <unistd.h>

namespace dash {

#define NBT_DASH_SHARED_LOCK "/fs/ram3/boost-and-torque-reader.lock"

enum { kLockRetries = 6, kLockRetryMs = 6500 };

// does that process hold the lock? Only asks, takes nothing. Not for a caller that holds the lock itself: closing any
// descriptor of the file drops every fcntl lock the process has on it (asking about its own pid opens nothing)
inline bool lockHeldBy(pid_t pid, const char* path = NBT_DASH_SHARED_LOCK) {
    if (pid == getpid()) return false;
    const int fd = open(path, O_RDONLY);
    if (fd < 0) return false;
    struct flock l;
    memset(&l, 0, sizeof l);
    l.l_type = F_WRLCK;
    l.l_whence = SEEK_SET;
    const bool held = fcntl(fd, F_GETLK, &l) == 0 && l.l_type != F_UNLCK && l.l_pid == pid;
    close(fd);
    return held;
}

class ReaderLock {
public:
    ReaderLock() : fd_(-1) {}
    ~ReaderLock() { release(); }

    // non-blocking; false when another process holds it or the file cannot be opened
    bool take(const char* path = NBT_DASH_SHARED_LOCK) {
        if (fd_ >= 0) return true;
        const int fd = open(path, O_WRONLY | O_CREAT, 0644);
        if (fd < 0) return false;
        struct flock l;
        memset(&l, 0, sizeof l);
        l.l_type = F_WRLCK;
        l.l_whence = SEEK_SET;
        if (fcntl(fd, F_SETLK, &l) == -1) { close(fd); return false; }
        fd_ = fd;
        return true;
    }

    void release() {
        if (fd_ >= 0) { close(fd_); fd_ = -1; }   // closing drops the lock
    }

    bool held() const { return fd_ >= 0; }

private:
    ReaderLock(const ReaderLock&);
    ReaderLock& operator=(const ReaderLock&);
    int fd_;
};

}

#endif
