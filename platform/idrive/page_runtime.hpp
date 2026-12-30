// SPDX-License-Identifier: GPL-3.0-only
#ifndef PLATFORM_IDRIVE_PAGE_RUNTIME_HPP
#define PLATFORM_IDRIVE_PAGE_RUNTIME_HPP
#include "platform/idrive/startup_guard.hpp"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

namespace page_runtime {
const off_t log_limit = 256 * 1024;

inline uint64_t now_ms() {
    timespec now = {0, 0};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return uint64_t(now.tv_sec) * 1000 + unsigned(now.tv_nsec) / 1000000;
}

// a whole record of at most size - 1 bytes, ended with a zero; false when it is missing, empty, longer or holds a zero
inline bool read_record(const char* path, char* out, unsigned size) {
    const int fd = open(path, O_RDONLY);
    if (fd < 0) return false;
    unsigned total = 0;
    ssize_t n = 0;
    while (total < size) {
        n = read(fd, out + total, size - total);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        total += unsigned(n);
    }
    close(fd);
    if (n < 0 || !total || total >= size || memchr(out, 0, total)) return false;
    out[total] = 0;
    return true;
}

// each line starts with the seconds since the head unit started
inline void log(const char* log_path, const char* message) {
    char buffer[176];
    const uint64_t now = now_ms();
    int length = snprintf(buffer, sizeof buffer, "%u.%03u %s\n",
                          unsigned(now / 1000), unsigned(now % 1000), message);
    if (length <= 0) return;
    if (unsigned(length) >= sizeof buffer) {   // too long: cut, and still one line
        length = int(sizeof buffer) - 1;
        buffer[length - 1] = '\n';
    }
    const int fd = open(log_path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd >= 0) {
        if (lseek(fd, 0, SEEK_END) > log_limit) ftruncate(fd, 0);
        write(fd, buffer, length);
        close(fd);
    }
}
}
#endif
