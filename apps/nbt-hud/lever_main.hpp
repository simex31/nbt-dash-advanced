// SPDX-License-Identifier: GPL-3.0-only
// "nbt_hud --lever": the process that asks the gearbox for D, S or M (lever.hpp). The plugin starts it when its checkbox is
// ticked and with iDrive, if it is ticked then. It ends when the checkbox is unticked, with the app's other switches, when iDrive goes away,
// or when it has given up.
//
// It opens a MOST link of its own only once the service asks for the lever, and a link can be closed by ending the process only.
// So to leave the tunnel it starts itself anew in its own place (execv: the same process number and parent, every file
// and connection closed), with what it has to remember as arguments: nbt_hud --lever LINKS NOPROGRAM NOTBEFORE.
#ifndef APPS_NBT_HUD_LEVER_MAIN_HPP
#define APPS_NBT_HUD_LEVER_MAIN_HPP

#include "apps/nbt-hud/lever.hpp"
#include "core/demand.hpp"
#include "core/lock.hpp"
#include "apps/nbt-hud/ram_files.h"
#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/stat.h>

namespace hud {

struct SharedLock : TunnelLock {
    dash::ReaderLock lock;
    bool take() { return lock.take(NBTHUD_ROOT NBT_DASH_SHARED_LOCK); }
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

// the service's side of it: its word is renewed once a second while it holds, and gone in the step in which it does not any more
class LeverAsk {
public:
    LeverAsk(const char* path, const char* temporary) : path_(path), temporary_(temporary), last_(-1) { unlink(path); }
    void step(bool ask, long long now) {
        if (!ask) { if (last_ >= 0) unlink(path_); last_ = -1; return; }
        if (last_ >= 0 && now - last_ < 1000) return;
        char text[32];
        last_ = now;
        snprintf(text, sizeof text, "%lld\n", now);
        replaceSmall(path_, temporary_, text);
    }
private:
    const char *path_, *temporary_;
    long long last_;
};

inline LeverCarry leverCarry(int argc, char** argv) {
    LeverCarry c;
    if (argc != 5) return c;
    c.links = atoi(argv[2]); c.noProgram = atoi(argv[3]) != 0; c.notBefore = atoll(argv[4]);
    return c;
}
inline bool there(const char* path) { return access(path, F_OK) == 0; }

// what ends the process: 0 nothing. young: just started, when a stop file may be one that the service is about to remove
inline const char* leverEnd(pid_t parent, bool young) {
    static const char* const usb[] = {NBTHUD_ROOT "/fs/usb0/disable_nbthud.txt", NBTHUD_ROOT "/fs/usb1/disable_nbthud.txt"};
    if (!there(NBTHUD_LEVER)) return "unticked";
    if (!young && there(RAM3_NBTHUD_STOP)) return "the stop file";
    if (there(usb[0]) || there(usb[1])) return "disable_nbthud.txt on a USB stick";
    if (there(NBTHUD_HOME "/disabled") || !there(NBTHUD_HOME "/armed")) return "the app was switched off";
    return parent <= 1 || getppid() != parent ? "iDrive went away" : 0;
}

// clock: monotonic ms; stopped: set by a signal. Returns the exit code, or does not return: it becomes another process
template <class LinkT>
int leverRun(int argc, char** argv, LinkT& link, Log& log, long long (*clock)(), const volatile sig_atomic_t& stopped) {
    dash::ReaderLock one, linked;
    // one that was unticked a moment ago is still on its way out
    bool mine = false;
    for (int i = 0; i < 21 && !(mine = one.take(RAM3_NBTHUD_LEVER_LOCK)); ++i) usleep(50000);
    if (!mine) return 4;
    const LeverCarry carry = leverCarry(argc, argv);
    if (argc < 5) log.line("asks the gearbox for D, S or M while the HUD shows a forward gear");
    unlink(RAM3_NBTHUD_LEVER);
    SharedLock lock;
    LeverReader reader(link, lock, log, carry);
    const pid_t parent = getppid();
    const long long began = clock();
    unsigned written = 0;
    const char* why = 0;
    char failed[96];
    for (;;) {
        const long long now = clock();
        // all of it looked at before every step, so that no request goes out after a switch was turned
        why = stopped ? "a signal" : leverEnd(parent, now - began < 2000);
        if (!why && reader.over()) why = "given up";
        if (why) break;                                      // before the pause: whoever ticks again at once finds the lock free
        char ask[32], want[80];
        smallFile(RAM3_NBTHUD_LEVER_ASK, ask, sizeof ask);
        smallFile(NBTHUD_ROOT "/fs/ram3/nbtdash-want", want, sizeof want);
        const bool on = there(NBTHUD_DRAW);
        const bool wanted = leverAsked(ask, now) && !there(NBTHUD_ROOT NBT_DASH_HMI_DOWN) && !there(NBTHUD_ROOT NBT_DASH_HMI_DOWN_LITE);
        // the shared lock is not looked at while it is ours: closing the file would drop it
        bool others = dashWants(want, now) || (!lock.lock.held() && dash::lockHeld(NBTHUD_ROOT NBT_DASH_SHARED_LOCK));
        // told to NBT Dash's reader before the link is opened. It goes with the process, as the link does
        if (!reader.connected() && reader.wouldConnect(now, wanted && on, others)) {
            linked.take(NBTHUD_ROOT NBT_DASH_LEVER_LINK_LOCK);
            // its page writes the want file before it starts the reader: asked for since, it is seen here, or the reader sees the lock
            smallFile(NBTHUD_ROOT "/fs/ram3/nbtdash-want", want, sizeof want);
            others = dashWants(want, now);
            if (others) linked.release();
        }
        reader.step(now, wanted, others, on);
        if (reader.reads() != written && replaceSmall(RAM3_NBTHUD_LEVER, RAM3_NBTHUD_LEVER ".tmp", leverLine(reader.value()))) written = reader.reads();
        if (reader.leave()) {
            unlink(RAM3_NBTHUD_LEVER);
            const LeverCarry c = reader.carry();
            char links[12], program[4], before[24];
            snprintf(links, sizeof links, "%d", c.links); snprintf(program, sizeof program, "%d", int(c.noProgram));
            snprintf(before, sizeof before, "%lld", c.notBefore);
            char option[] = "--lever";
            char* const next[] = {argv[0], option, links, program, before, 0};
            for (int fd = 3; fd < 1024; ++fd) fcntl(fd, F_SETFD, FD_CLOEXEC);
            execv(argv[0], next);
            const int error = errno;
            snprintf(failed, sizeof failed, "it could not start itself anew (errno %d, %s)", error, strerror(error));
            why = failed;                                    // ending closes the link just as well
            break;
        }
        usleep(reader.busy() ? 10000 : reader.connected() ? 20000 : 250000);
    }
    unlink(RAM3_NBTHUD_LEVER);
    char line[180];
    snprintf(line, sizeof line, "end: %s, %u requests, %u values", why, reader.requests(), reader.reads());
    log.line(line);
    return 0;
}

}
#endif
