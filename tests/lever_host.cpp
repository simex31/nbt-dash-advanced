// SPDX-License-Identifier: GPL-3.0-only
// nbt_hud --lever on a PC, for tests/test_hud_lever_process.py: the real process loop (apps/nbt-hud/lever_main.hpp) with a pretend link. The
// link is an open file with a lock on it, so that it closes as the head unit's would: with the process or its replacement only.
// Every connection and request goes into the file "events" with its time. Built with NBTHUD_ROOT set to the test's folder.
#include "apps/nbt-hud/lever_main.hpp"
#include "core/logfile.hpp"
#include <time.h>

namespace {
volatile sig_atomic_t g_stop = 0;
void stop(int) { g_stop = 1; }
long long nowMs() { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
void event(const char* what) {
    FILE* f = fopen(NBTHUD_ROOT "/events", "a");
    if (f) { fprintf(f, "%s %lld\n", what, nowMs()); fclose(f); }
}
struct FileLink : dash::Link {
    dash::ReaderLock open; dash::Bytes answer; long long at;
    FileLink() : at(0) {}
    bool start() { event("connect"); return open.take(NBTHUD_ROOT "/link"); }
    bool ready() { return open.held(); }
    bool registered() { return open.held(); }
    bool send(const dash::Bytes& f) {
        event("send");
        const uint8_t lever[] = {0xF0, 0x63, 0x71, 0x01, 0x0F, 0x0B, 0x18, 0x00, 0x09, 0x62, 0xDA, 0x27, 0, 4, 0, 3, 0, 0};
        if (f[10] == 0xDA) { answer.assign(lever, lever + sizeof lever); at = nowMs() + 60; }
        return true;
    }
    int sent() { return 1; }
    bool take(dash::Bytes& f) { if (answer.empty() || nowMs() < at) return false; f = answer; answer.clear(); return true; }
    const char* failure() { return hud::there(NBTHUD_ROOT "/lost") ? "link-state" : 0; }
    void counters(char* line, unsigned) { line[0] = 0; }
};
struct HostLog : hud::Log {
    dash::LogFile file;
    HostLog() : file(RAM3_NBTHUD_LEVER_LOG) {}
    void line(const char* t) { file.line(t); }
};
}

int main(int argc, char** argv) {
    signal(SIGTERM, stop);
    static FileLink link; HostLog log;
    _exit(hud::leverRun(argc, argv, link, log, &nowMs, g_stop));
}
