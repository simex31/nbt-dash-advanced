// SPDX-License-Identifier: GPL-3.0-only
// "nbt_hud --lever": the process that asks the gearbox for D, S or M (lever.hpp). The plugin starts it when its checkbox is
// ticked and with iDrive, if it is ticked then. It opens its own MOST link only once the service asks for the first time, and
// ends when the checkbox is unticked, with the app's other switches, when iDrive goes away, or when it has given up.
#ifndef APPS_NBT_HUD_LEVER_MAIN_HPP
#define APPS_NBT_HUD_LEVER_MAIN_HPP

#include "apps/nbt-dash/reader/most_link.hpp"
#include "apps/nbt-hud/lever.hpp"
#include "core/demand.hpp"
#include "core/lock.hpp"

namespace hud {

struct SharedLock : TunnelLock {
    dash::ReaderLock lock;
    bool take() { return lock.take(); }
    void release() { lock.release(); }
};

// a small RAM file's first line with its line break, "" when there is none
inline void smallFile(const char* path, char* out, size_t size) {
    out[0] = 0;
    const int fd = open(path, O_RDONLY);
    if (fd < 0) return;
    const ssize_t n = read(fd, out, size - 1);
    close(fd);
    out[n > 0 ? n : 0] = 0;
}
inline bool replaceSmall(const char* path, const char* temporary, const std::string& text) {
    const int fd = open(temporary, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return false;
    const bool ok = write(fd, text.data(), text.size()) == ssize_t(text.size());
    return close(fd) == 0 && ok && rename(temporary, path) == 0;
}
// the service's word, a monotonic time in ms, younger than 2.5 s
inline bool leverAsked(const char* text, long long now) {
    long long at = 0;
    return sscanf(text, "%lld", &at) == 1 && at > 0 && now >= at && now - at < kLeverAskMs;
}
// NBT Dash's page asks for values (core/records.hpp), or did 2 s ago: its reader is there or about to start
inline bool dashWants(const char* text, long long now) {
    dash::Want w;
    return dash::parseWant(text, w) && now - w.ms < 2000;
}

}
#endif
