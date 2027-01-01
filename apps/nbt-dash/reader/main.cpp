// SPDX-License-Identifier: GPL-3.0-only
// nbt_dash_reader: the page starts it when it wants values or a fault scan; it reads through the tunnel and leaves
// 10 s after the page stops asking. "nbt_dash_reader --probe [folder]" is the first read in a car (app.hpp): the
// value files from folder (default: the install folder), every frame in /fs/ram3/nbtdash-probe.log.
// Built for the head unit with the MOST link; with NBTDASH_HOST_LINK for a PC, against a pretend car named by
// NBTDASH_FAKE_CAR, under the folder NBTDASH_ROOT.
#include "apps/nbt-dash/reader/app.hpp"
#include "core/lock.hpp"
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef NBTDASH_HOST_LINK
#include "apps/nbt-dash/reader/host_link.hpp"
#else
#include "apps/nbt-dash/reader/most_link.hpp"
#endif

namespace {

volatile sig_atomic_t stopping = 0;

void stop(int) { stopping = 1; }

long long nowMs() {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return -1;
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

// signals, and stdout to /dev/null: the MOST client prints a line per message, which must never reach a log
bool setup() {
    struct sigaction action;
    memset(&action, 0, sizeof action);
    action.sa_handler = &stop;
    if (sigemptyset(&action.sa_mask) || sigaction(SIGTERM, &action, NULL) || sigaction(SIGINT, &action, NULL) ||
        signal(SIGPIPE, SIG_IGN) == SIG_ERR) return false;
    const int sink = open("/dev/null", O_WRONLY);
    if (sink < 0) return false;
    const bool ok = dup2(sink, STDOUT_FILENO) >= 0;
    if (sink != STDOUT_FILENO) close(sink);
    return ok;
}

}

int main(int argc, char** argv) {
    using namespace dash;
    const bool probe = argc >= 2 && !strcmp(argv[1], "--probe");
    if (argc > (probe ? 3 : 1)) return kExitUsage;
#ifdef NBTDASH_HOST_LINK
    const char* root_env = getenv("NBTDASH_ROOT");
    const std::string root = root_env ? root_env : "";
#else
    const std::string root;
#endif
    if (!setup()) return kExitLocal;
    ReaderPaths paths(root);
    if (probe && argc == 3) {   // value files from another folder (a copy in RAM, when nothing is installed)
        const std::string folder = argv[2];
        if (folder.empty() || folder[0] != '/' || folder.find("..") != std::string::npos) return kExitUsage;
        paths.home = root + folder;
    }
    LogFile log(root + "/fs/ram3/nbtdash-reader.log");
    ReaderLock lock;
    if (!takeFromLever(lock, (root + NBT_DASH_SHARED_LOCK).c_str(), (root + NBT_DASH_LEVER_LINK_LOCK).c_str())) {
        log.line("another tunnel reader holds the lock (exit 4)");
        return kExitLocked;
    }
    // NBT HUD may be on the tunnel for its gear letter. It has seen the page's want file and is leaving: 20 ms as a rule, 1 s at most
    for (int i = 0; i < 50 && lockHeld((root + NBT_DASH_LEVER_LINK_LOCK).c_str()); ++i) usleep(20000);
    unlink(paths.restart.c_str());   // a restart asked of an earlier reader that was gone already: done by this start
    long long now = nowMs();
    if (now < 0) return kExitLocal;
    char line[64];
    snprintf(line, sizeof line, "start pid=%d", int(getpid()));
    log.line(line);
#ifndef NBTDASH_HOST_LINK
    // the MOST server version an earlier start chose (app.hpp); the environment wins
    if (!getenv("NBT_MOST_MINOR")) {
        char minor[2] = {char('0' + mostMinor(root + "/fs/ram3/nbtdash-most-minor")), 0};
        setenv("NBT_MOST_MINOR", minor, 1);
        snprintf(line, sizeof line, "MOST server 4.%s", minor);
        log.line(line);
    }
#endif
#ifdef NBTDASH_HOST_LINK
    static FakeCar car;
    const char* name = getenv("NBTDASH_FAKE_CAR");
    if (!sampleCar(name ? name : "f15-30d", car)) return kExitUsage;
    static HostLink link(car, now);
#else
    static MostLink link;
#endif
    static LogFile probe_log(root + "/fs/ram3/nbtdash-probe.log");
    if (probe) {   // a fresh log for each probe
        remove((root + "/fs/ram3/nbtdash-probe.log").c_str());
        remove((root + "/fs/ram3/nbtdash-probe.log.old").c_str());
    }
    ReaderApp app(paths, link, log, now, probe ? &probe_log : 0);
    int code = kRunning;
    while (code == kRunning) {
        if (stopping) { log.line("stopped by a signal"); code = kExitIdle; break; }
        const long long t = nowMs();
        if (t < now) { log.line("clock went back (exit 3)"); code = kExitLocal; break; }
        now = t;
        code = app.step(now);
        usleep(app.phase() == ReaderApp::kIdle && !probe ? 25000 : 10000);   // 10 ms while reading, as the F10
    }
    // DSI keeps its callbacks until the process ends: no destructors, no joins
    _exit(code);
}
