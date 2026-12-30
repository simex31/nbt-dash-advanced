// SPDX-License-Identifier: GPL-3.0-only
// file markers for page startup and proof
#ifndef PLATFORM_IDRIVE_STARTUP_GUARD_HPP
#define PLATFORM_IDRIVE_STARTUP_GUARD_HPP

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

namespace page_guard {
struct Paths {
    const char *directory, *armed, *attempt, *attempt_tmp, *disabled, *disabled_tmp;
    const char *loaded, *usb0, *usb1;
    const char *usb2, *usb3;   // two more kill files, optional (added by NBT Dash, 2026-12: its own and nbt-aacp's)
    const char *usb4, *usb5;   // and two more, optional (NBT Dash, 2026-12: BimmerConnect Lite's)
};

inline bool absent(const char* path);
inline bool usb_disabled(const Paths& paths) {
    const char* const all[6] = {paths.usb0, paths.usb1, paths.usb2, paths.usb3, paths.usb4, paths.usb5};
    for (unsigned i = 0; i < 6; ++i)
        if (all[i] && !absent(all[i])) return true;
    return false;
}

inline bool absent(const char* path) {
    return access(path, F_OK) == -1 && errno == ENOENT;
}

inline void sync_directory(const char* directory) {
    const int fd = open(directory, O_RDONLY);
    if (fd >= 0) {
        fsync(fd);
        close(fd);
    }
    // as nbt-aacp's guard (src/srm/aa_guard.c): a hard watchdog reboot before QNX6's periodic metadata commit must
    // not lose a mark, so the whole file system is flushed too (added by NBT Dash, 2026-12)
    sync();
}

// a small file replaced in one step and on the flash when this returns true: the temporary is written and synced,
// renamed, and the folder and the file system are flushed (added by NBT Dash, 2026-12: mark() with other words)
inline bool write_file(const char* directory, const char* path, const char* temporary, const char* text) {
    // a temporary left by a power cut must not block every later start
    unlink(temporary);
    const int fd = open(temporary, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return false;
    size_t length = 0;
    while (text[length]) ++length;
    size_t done = 0;
    while (done < length) {
        const ssize_t n = write(fd, text + done, length - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        done += size_t(n);
    }
    const bool written = done == length && fsync(fd) == 0;
    const bool closed = close(fd) == 0;
    if (written && closed && rename(temporary, path) == 0) {
        sync_directory(directory);
        // the final name must be on the flash too, not only the temporary's contents
        const int final_fd = open(path, O_WRONLY);
        if (final_fd >= 0) {
            const bool synced = fsync(final_fd) == 0;
            if (close(final_fd) == 0 && synced) return true;
        }
        return false;
    }
    unlink(temporary);
    return false;
}

inline bool mark(const char* directory, const char* path, const char* temporary) {
    return write_file(directory, path, temporary, "1\n");
}

inline bool allow(const Paths& paths, const char*& decision) {
    if (usb_disabled(paths)) {
        decision = "skip: USB disable";
        return false;
    }
    if (!absent(paths.disabled)) {
        decision = "skip: disabled";
        return false;
    }
    const bool same_boot = !absent(paths.loaded);
    if (same_boot || !absent(paths.attempt)) {
        const bool disabled = mark(paths.directory, paths.disabled, paths.disabled_tmp);
        if (same_boot) decision = disabled ? "skip: same-boot restart; disabled" :
                                             "skip: same-boot restart; disabled write failed";
        else decision = disabled ? "skip: unproven attempt; disabled" :
                                  "skip: unproven attempt; disabled write failed";
    } else if (access(paths.armed, F_OK) != 0) decision = "skip: not armed";
    else if (!mark(paths.directory, paths.attempt, paths.attempt_tmp)) {
        // the mark may be in place although its last flush failed: nothing loads, so the next boot must not count it
        if (unlink(paths.attempt) == 0) sync_directory(paths.directory);
        decision = "skip: attempt write failed";
    } else {
        const int fd = open(paths.loaded, O_WRONLY | O_CREAT | O_EXCL, 0644);
        if (fd >= 0 && close(fd) == 0) {
            decision = "load: attempt recorded";
            return true;
        }
        // nothing loads: no mark stays that would switch the app off later
        // (not when the RAM mark is there already: another load of this boot owns both marks)
        if (fd >= 0) unlink(paths.loaded);
        if ((fd >= 0 || errno != EEXIST) && unlink(paths.attempt) == 0) sync_directory(paths.directory);
        decision = "skip: RAM mark write failed";
    }
    return false;
}

// A start that was proven once is only watched within one boot, so it writes nothing to flash.
inline bool allow_proven(const Paths& paths, const char*& decision) {
    if (usb_disabled(paths)) decision = "skip: USB disable";
    else if (!absent(paths.disabled)) decision = "skip: disabled";
    else if (!absent(paths.loaded)) {
        decision = mark(paths.directory, paths.disabled, paths.disabled_tmp) ?
            "skip: same-boot restart; disabled" : "skip: same-boot restart; disabled write failed";
    } else if (access(paths.armed, F_OK) != 0) decision = "skip: not armed";
    else {
        const int fd = open(paths.loaded, O_WRONLY | O_CREAT | O_EXCL, 0644);
        if (fd >= 0 && close(fd) == 0) {
            decision = "load: proven earlier";
            return true;
        }
        if (fd >= 0) unlink(paths.loaded);
        decision = "skip: RAM mark write failed";
    }
    return false;
}

inline bool prove(const Paths& paths) {
    if (unlink(paths.attempt) != 0) return false;
    sync_directory(paths.directory);
    return true;
}
}
#endif
