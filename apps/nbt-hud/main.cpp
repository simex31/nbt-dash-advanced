// SPDX-License-Identifier: GPL-3.0-only
// nbt_hud: engine rpm in the F15's head-up display (apps/nbt-hud/README.md).
//
//   nbt_hud --service        as the installed app starts it: the plugin (libNbtHud.so) starts it once per boot, after
//                            its startup guard let the plugin load. It waits 5 s, iDrive's start first, reads more
//                            options from NbtHud/options, draws only while NbtHud/draw exists (the page's checkbox),
//                            and runs until iDrive goes away, the app is switched off or a stop below
//   nbt_hud --lever          as the plugin starts it too, with D, S or M ticked: asks the gearbox (lever_main.hpp)
//   nbt_hud [--draw] [--guidance-active] [--get-rpm] [--max-rpm N] [--minutes N]
//                            a run by hand over SSH, for a test: ends after --minutes (30)
//
// The installed service guards its drawing (draw_guard.hpp): before its first command into the HUD it leaves
// draw-attempt on flash, and 2 minutes of drawing prove the install's drawing once (draw-proven). A draw-attempt left
// from an earlier start without the proof switches the HUD rpm off (the draw file goes), so a drawing that took the head
// unit down cannot come back at every start. A run by hand has no guard: it is not started again by itself.
//
// Without the draw file the service is off: it opens no MOST link before the HUD rpm is first switched on, and once it is
// off again it drops every message unread (a link cannot be closed safely while the process runs). A run by hand
// without --draw only listens: it logs which messages of the car's Vehicle block arrive, how often, and the rpm, and
// sends nothing. Either way it ends at once on /fs/ram3/nbthud-stop, disable_nbthud.txt on a
// USB stick, the app's "disabled" file or a missing "armed" (the installer's switch off and uninstall), or SIGTERM.
// Only one runs at a time (an fcntl lock). Exit codes: 0 done, 2 bad options, 3 setup failed, 4 already running.
//
// Files in RAM:
//   /fs/ram3/nbthud.log      the log: 64 KB and .old (core/logfile.hpp), never one line per message
//   /fs/ram3/nbthud-status   one line, rewritten every 2 s: a code for the page, state, rpm, its age, counters
//
// Threads: the DSI callback thread only copies messages into a fixed ring; the main thread runs the logic every
// 20 ms; one sender thread makes the DSI sends (a DSI send has no timeout: docs/FINDINGS.md), 15 ms apart as
// nbt_cluster does. The process ends with _exit(): DSI keeps its callbacks until then.
#include "apps/nbt-hud/cluster_store.hpp"
#include "apps/nbt-hud/draw_guard.hpp"
#include "apps/nbt-hud/hud.hpp"
#include "apps/nbt-hud/lever_main.hpp"
#include "apps/nbt-hud/nav_log.hpp"
#include "apps/nbt-hud/ram_files.h"
#include "core/lock.hpp"
#include "core/logfile.hpp"
#include "core/most_version.hpp"
#include "platform/most-dsi/most/client.hpp"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

namespace {

namespace most = nbt::most;

const char* const kLockFile = RAM3_NBTHUD_LOCK;
const char* const kStopFile = RAM3_NBTHUD_STOP;
const char* const kLogFile = RAM3_NBTHUD_LOG;
const char* const kStatusFile = RAM3_NBTHUD_STATUS;
const char* const kDisabled = NBTHUD_HOME "/disabled";
const char* const kArmed = NBTHUD_HOME "/armed";
const long long kSettleMs = 3000;          // after a switch on: as long as a burst of somebody else's drawings takes to show
const long long kServiceDelayMs = 5000;    // iDrive's start goes first; as long as the page waits before it asks for the engine speed
// the phone's guidance: nbt-aacp (nbt_cluster reads the same file) and BimmerConnect Lite
const char* const kNavState[] = {"/fs/ram3/nbt-aa-native/nav.state", "/fs/ram3/bcl-native/nav.state"};
const char* const kHmiDown[] = {"/fs/ram3/bcl-hmi-down", "/fs/ram3/nbt-aa-hmi-down"};
const char* const kUsbStop[] = {"/fs/usb0/disable_nbthud.txt", "/fs/usb1/disable_nbthud.txt"};

volatile sig_atomic_t g_signal = 0;
void onSignal(int) { g_signal = 1; }

long long nowMs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

struct FileLog : hud::Log {
    dash::LogFile file;
    explicit FileLog(const char* path) : file(path) {}
    void line(const char* text) {
        const long long t = nowMs();
        char b[300];
        snprintf(b, sizeof b, "%7lld.%03lld %s", t / 1000, t % 1000, text);
        file.line(b);
    }
};

// ---- the callback thread's ring -----------------------------------------------------------------------------------

const unsigned kRing = 512;
pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
hud::In g_ring[kRing];
unsigned g_head = 0, g_count = 0, g_dropped = 0;
most::LinkState g_link = most::kDetached;
bool g_listen = false;             // off: messages are dropped in the callback

void keep(const most::View& m) {
    pthread_mutex_lock(&g_mx);
    if (!g_listen) { pthread_mutex_unlock(&g_mx); return; }
    if (g_count == kRing) { ++g_dropped; pthread_mutex_unlock(&g_mx); return; }   // the loop is behind: drop, never grow
    hud::In& e = g_ring[(g_head + g_count) % kRing];
    e.src = m.src; e.dst = m.dst; e.fblock = m.fblock; e.inst = m.inst; e.fkt = m.fkt; e.op = m.op;
    e.data.assign(m.data, m.data + (m.len > 64 ? 64 : m.len));   // nothing we read is longer; a bitmap answer is cut
    ++g_count;
    pthread_mutex_unlock(&g_mx);
}
void onMessage(const most::View& m, void*) { keep(m); }

// HUD settings > Navigation log: every message that reaches us, cut, in a ring of its own, so none of the rpm's are lost
hud::Heard g_heard[kRing];
unsigned g_heardHead = 0, g_heardCount = 0, g_heardLost = 0;
bool g_hear = false;
void onAny(const most::View& m, most::MsgClass c, void*) {
    if (c != most::kNormal && c != most::kNoInfo) return;
    pthread_mutex_lock(&g_mx);
    if (g_hear && g_listen) {
        if (g_heardCount == kRing) ++g_heardLost;
        else {
            hud::Heard& e = g_heard[(g_heardHead + g_heardCount++) % kRing];
            e.src = m.src; e.dst = m.dst; e.fkt = m.fkt; e.fblock = m.fblock; e.inst = m.inst; e.op = m.op; e.len = uint32_t(m.len);
            memcpy(e.data, m.data, m.len > sizeof e.data ? sizeof e.data : m.len);
        }
    }
    pthread_mutex_unlock(&g_mx);
}
void hear(bool on) {
    pthread_mutex_lock(&g_mx);
    if (on != g_hear) { g_hear = on; g_heardCount = 0; g_heardLost = 0; }
    pthread_mutex_unlock(&g_mx);
}
unsigned takeHeard(hud::Heard (&batch)[kRing], unsigned& lost) {
    pthread_mutex_lock(&g_mx);
    const unsigned n = g_heardCount;
    for (unsigned i = 0; i < n; ++i) batch[i] = g_heard[(g_heardHead + i) % kRing];
    g_heardHead = (g_heardHead + n) % kRing; g_heardCount = 0;
    lost = g_heardLost; g_heardLost = 0;
    pthread_mutex_unlock(&g_mx);
    return n;
}

// the main loop's side: everything waiting, oldest first, and how many. The buffers are swapped and stay in use, so
// nothing is allocated or freed while the callback thread waits for the lock. Called with the lock held
unsigned takeAll(hud::In (&batch)[kRing]) {
    const unsigned n = g_count;
    for (unsigned i = 0; i < n; ++i) {
        hud::In& from = g_ring[(g_head + i) % kRing];
        hud::In& to = batch[i];
        to.src = from.src; to.dst = from.dst; to.fblock = from.fblock; to.inst = from.inst; to.fkt = from.fkt;
        to.op = from.op;
        to.data.swap(from.data);
    }
    g_head = (g_head + n) % kRing;
    g_count = 0;
    return n;
}
void onLink(most::LinkState s, void*) { pthread_mutex_lock(&g_mx); g_link = s; pthread_mutex_unlock(&g_mx); }

// ---- the sender thread --------------------------------------------------------------------------------------------

most::Client g_most;
const unsigned kQueue = 128;       // the fields hidden, shown again and a gear drawn are about 60
pthread_cond_t g_wake = PTHREAD_COND_INITIALIZER;
hud::Out g_queue[kQueue];
unsigned g_qHead = 0, g_qCount = 0, g_qFull = 0, g_sendFailed = 0;
long long g_sendingSince = 0;       // a send in progress since then (0: none)

// what waits is given up, so that the commands that hide our fields still fit (or a phone route's first arrow is not wiped)
unsigned dropWaiting() {
    pthread_mutex_lock(&g_mx);
    const unsigned n = g_qCount;
    g_qCount = 0;
    pthread_mutex_unlock(&g_mx);
    return n;
}

struct QueueSink : hud::Sink {
    void send(const hud::Out& m) {
        pthread_mutex_lock(&g_mx);
        if (g_qCount == kQueue) ++g_qFull;
        else { g_queue[(g_qHead + g_qCount) % kQueue] = m; ++g_qCount; pthread_cond_signal(&g_wake); }
        pthread_mutex_unlock(&g_mx);
    }
    unsigned waiting() {
        pthread_mutex_lock(&g_mx);
        const unsigned n = g_qCount + (g_sendingSince ? 1 : 0);
        pthread_mutex_unlock(&g_mx);
        return n;
    }
    unsigned drop() { return dropWaiting(); }
};

void* sender(void*) {
    most::Msg m;                           // kept: its buffer goes round with the queue's
    m.varVal = 0; m.src = 0; m.hdrTag = 0xFFFFu;
    for (;;) {
        pthread_mutex_lock(&g_mx);
        while (!g_qCount) pthread_cond_wait(&g_wake, &g_mx);
        hud::Out& o = g_queue[g_qHead];
        m.txType = o.tx; m.varTag = o.varTag; m.dst = o.dst; m.fblock = o.fblock; m.inst = o.inst; m.fkt = o.fkt;
        m.opType = o.op;
        m.data.swap(o.data);
        g_qHead = (g_qHead + 1) % kQueue; --g_qCount;
        g_sendingSince = nowMs();
        pthread_mutex_unlock(&g_mx);
        const bool ok = g_most.send(m);
        pthread_mutex_lock(&g_mx);
        g_sendingSince = 0;
        if (!ok) ++g_sendFailed;
        pthread_mutex_unlock(&g_mx);
        usleep(15000);                     // a few ms between commands, like the NBT's own bursts (nbt_cluster)
    }
    return NULL;
}

// ---- the head unit's state ----------------------------------------------------------------------------------------

bool exists(const char* path) { return access(path, F_OK) == 0; }

// nav.state younger than 15 s with status 1 (guiding) or 3 (rerouting); the wall clock can jump back an hour about
// 3 min after boot (docs/FINDINGS.md), so a file "from the future" by more than 5 s counts as old
bool guides(const char* path) {
    struct stat st;
    if (stat(path, &st) != 0) return false;
    const long age = long(time(NULL) - st.st_mtime);
    if (age < -5 || age > 15) return false;
    FILE* f = fopen(path, "r");
    if (!f) return false;
    char line[128];
    int status = 0;
    while (fgets(line, sizeof line, f)) if (!strncmp(line, "status=", 7)) status = atoi(line + 7);
    fclose(f);
    return status == 1 || status == 3;
}
// a small file's first character, 0 when there is none
char firstChar(const char* path) {
    const int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    char c = 0;
    const bool ok = read(fd, &c, 1) == 1;
    close(fd);
    return ok ? c : 0;
}
// iDrive's driving.gear as the plugin last wrote it, 0 when it did not yet
int gearNumber() {
    const int fd = open(RAM3_NBTHUD_GEAR, O_RDONLY);
    if (fd < 0) return 0;
    char b[8] = {0};
    const ssize_t n = read(fd, b, sizeof b - 1);
    close(fd);
    return n > 0 ? atoi(b) : 0;
}
// iDrive's driving.mode as the plugin last wrote it, 0 when it did not yet
int driveModeNumber() {
    const int fd = open(RAM3_NBTHUD_MODE, O_RDONLY);
    if (fd < 0) return 0;
    char b[8] = {0};
    const ssize_t n = read(fd, b, sizeof b - 1);
    close(fd);
    return n > 0 ? atoi(b) : 0;
}
bool phoneGuides() { return guides(kNavState[0]) || guides(kNavState[1]); }

void writeStatus(const std::string& s) {
    const std::string tmp = std::string(kStatusFile) + ".tmp";
    FILE* f = fopen(tmp.c_str(), "w");
    if (!f) return;
    const bool ok = fprintf(f, "%s\n", s.c_str()) > 0;
    if (fclose(f) == 0 && ok) rename(tmp.c_str(), kStatusFile);
}

bool readLine(const char* path, std::string& out) {
    FILE* f = fopen(path, "r");
    if (!f) return false;
    char b[256];
    const size_t n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    b[n] = 0;
    out = b;
    return true;
}

// the minor version of the MOST server to ask for (core/most_version.hpp)
void setMinor(FileLog& log) {
    if (getenv("NBT_MOST_MINOR")) return;
    const char minor[2] = {char('0' + dash::kMostMinor), 0};
    setenv("NBT_MOST_MINOR", minor, 1);
    char line[32];
    snprintf(line, sizeof line, "MOST server 4.%s", minor);
    log.line(line);
}

// The MOST link, once: at the start of a run by hand, and in the service when the HUD rpm is first switched on
bool openMost(FileLog& log) {
    setMinor(log);
    // listen: every Status of the Vehicle block, everything of the HUD terminal (to see the cluster's answers and who
    // else draws), and the size a 6WA-extended gives the navigation when the guidance moves. No Set, no notification request, nothing else is registered
    if (!g_most.addLinkListener(&onLink, NULL) || !g_most.setTap(&onAny, NULL) ||
        !g_most.addRoute(hud::kVehicle, 0, most::kAny, hud::kOpStatus, &onMessage, NULL) ||
        !g_most.addRoute(hud::kTerminal, most::kAny, most::kAny, most::kAny, &onMessage, NULL) ||
        !g_most.addRoute(hud::kNavStd, most::kAny, hud::kNavSize, most::kAny, &onMessage, NULL)) {
        log.line("MOST routes could not be added");
        return false;
    }
    pthread_t thread;
    if (pthread_create(&thread, NULL, &sender, NULL) != 0) { log.line("no sender thread"); return false; }
    pthread_detach(thread);
    if (!g_most.start("NBTHUD")) { log.line("the MOST server could not be opened"); return false; }
    return true;
}
// messages are taken in from now on, or dropped
void takeIn(bool on) {
    pthread_mutex_lock(&g_mx);
    g_listen = on;
    if (!on) g_count = 0;
    pthread_mutex_unlock(&g_mx);
}

// what ends both processes: a signal, the stop file, a USB stick, the app switched off, iDrive gone. 0: nothing
const char* ended(pid_t parent) {
    if (g_signal) return "a signal";
    if (exists(kStopFile)) return "the stop file";
    if (exists(kUsbStop[0]) || exists(kUsbStop[1])) return "disable_nbthud.txt on a USB stick";
    if (exists(kDisabled) || !exists(kArmed)) return "the app was switched off";
    return getppid() != parent ? "iDrive went away" : 0;
}

// nbt_hud --lever
int leverMain() {
    dash::ReaderLock one;
    if (!one.take(RAM3_NBTHUD_LEVER_LOCK)) return 4;
    const int sink = open("/dev/null", O_WRONLY);
    if (sink < 0 || dup2(sink, STDOUT_FILENO) < 0) return 3;
    if (sink != STDOUT_FILENO) close(sink);
    FileLog log(RAM3_NBTHUD_LEVER_LOG);
    log.line("asks the gearbox for D, S or M while the HUD shows a forward gear");
    setMinor(log);
    unlink(RAM3_NBTHUD_LEVER);
    static dash::MostLink link("NBTHUD_LEVER");
    hud::SharedLock lock;
    hud::LeverReader reader(link, lock, log);
    const pid_t parent = getppid();
    long long files = -1;
    unsigned written = 0;
    const char* why = 0;
    while (!why) {
        const long long now = nowMs();
        if (files < 0 || now - files >= 500) {
            files = now;
            why = ended(parent);
            if (!why && !exists(NBTHUD_LEVER)) why = "unticked";
        }
        char ask[32], want[80];
        hud::smallFile(RAM3_NBTHUD_LEVER_ASK, ask, sizeof ask);
        hud::smallFile("/fs/ram3/nbtdash-want", want, sizeof want);
        const bool wanted = !why && hud::leverAsked(ask, now) && !exists(kHmiDown[0]) && !exists(kHmiDown[1]);
        reader.step(now, wanted, hud::dashWants(want, now));
        if (reader.reads() != written && hud::replaceSmall(RAM3_NBTHUD_LEVER, RAM3_NBTHUD_LEVER ".tmp", hud::leverLine(reader.value()))) written = reader.reads();
        if (!why && reader.over()) why = "given up";
        usleep(reader.busy() ? 10000 : wanted ? 50000 : 250000);
    }
    unlink(RAM3_NBTHUD_LEVER);
    char line[80];
    snprintf(line, sizeof line, "end: %s, %u requests, %u values", why, reader.requests(), reader.reads());
    log.line(line);
    _exit(0);                           // DSI keeps its callbacks until then
}

}

int main(int argc, char** argv) {
    hud::Options o;
    std::string why;
    const bool service = argc == 2 && !strcmp(argv[1], "--service");
    const bool lever = argc == 2 && !strcmp(argv[1], "--lever");
    if (!service && !lever && !hud::parseOptions(argc, argv, o, why)) { fprintf(stderr, "nbt_hud: %s\n", why.c_str()); return 2; }
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = &onSignal;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGTERM, &sa, NULL) || sigaction(SIGINT, &sa, NULL)) return 3;
    signal(SIGHUP, SIG_IGN);            // started over SSH: the session may end first
    signal(SIGPIPE, SIG_IGN);
    if (lever) return leverMain();
    dash::ReaderLock lock;
    if (!lock.take(kLockFile)) { fprintf(stderr, "nbt_hud: already running\n"); return 4; }
    unlink(kStopFile);
    // the MOST client prints a line per message: never into a log or a terminal
    const int sink = open("/dev/null", O_WRONLY);
    if (sink < 0 || dup2(sink, STDOUT_FILENO) < 0) return 3;
    if (sink != STDOUT_FILENO) close(sink);
    FileLog log(kLogFile);
    FileLog navFile(RAM3_NBTHUD_NAV_LOG);
    static hud::NavLogOf<FileLog> navLog(navFile);
    static hud::Heard heard[kRing];
    char line[160];
    snprintf(line, sizeof line, "nbt_hud start pid=%d, %s", int(getpid()),
             service ? "the installed service" : "started by hand");
    log.line(line);
    const pid_t parent = getppid();
    const hud::DrawPaths drawPaths = {NBTHUD_HOME, NBTHUD_DRAW, NBTHUD_DRAW_ATTEMPT, NBTHUD_DRAW_ATTEMPT ".tmp",
                                      NBTHUD_DRAW_PROVEN, NBTHUD_DRAW_PROVEN ".tmp"};
    hud::DrawGuard guard(drawPaths);
    const hud::DrawPaths gearPaths = {NBTHUD_HOME, NBTHUD_GEAR, NBTHUD_GEAR_ATTEMPT, NBTHUD_GEAR_ATTEMPT ".tmp",
                                      NBTHUD_GEAR_PROVEN, NBTHUD_GEAR_PROVEN ".tmp"};
    hud::DrawGuard gearGuard(gearPaths);
    const hud::DrawPaths dialPaths = {NBTHUD_HOME, NBTHUD_GEAR, NBTHUD_DIAL_ATTEMPT, NBTHUD_DIAL_ATTEMPT ".tmp",
                                      NBTHUD_DIAL_PROVEN, NBTHUD_DIAL_PROVEN ".tmp"};
    hud::DrawGuard dialGuard(dialPaths);
    const hud::DrawPaths sportPaths = {NBTHUD_HOME, NBTHUD_GEAR, NBTHUD_SPORT_ATTEMPT, NBTHUD_SPORT_ATTEMPT ".tmp",
                                       NBTHUD_SPORT_PROVEN, NBTHUD_SPORT_PROVEN ".tmp"};
    hud::DrawGuard sportGuard(sportPaths);
    if (service) {
        // before the draw file is read: a drawing the head unit did not survive switches the HUD rpm off
        const hud::DrawGuard::Start start = guard.start();
        if (start == hud::DrawGuard::kTripped)
            log.line("draw guard: the last drawing ended within 2 minutes (the head unit went down or was switched "
                     "off while drawing): HUD rpm switched off. Switch it on again for one more try");
        else if (start == hud::DrawGuard::kCleared) log.line("draw guard: an unproven drawing was left, cleared");
        else log.line(start == hud::DrawGuard::kProven ? "draw guard: drawing proven in this install"
                                                       : "draw guard: drawing not proven yet in this install");
    }
    if (service) {
        const char design = firstChar(NBTHUD_GEAR);
        if (design || page_guard::absent(NBTHUD_GEAR)) {      // a choice that cannot be read leaves the marks
            if (design != 'B') unlink(NBTHUD_GEAR_ATTEMPT);   // not drawn any more: nothing to switch off
            if (design != 'C') unlink(NBTHUD_DIAL_ATTEMPT);
            if (design != 'D') unlink(NBTHUD_SPORT_ATTEMPT);
        }
        if (dialGuard.start() == hud::DrawGuard::kTripped)
            log.line("draw guard: the rpm dial ended within 2 minutes: Dial switched off. Tick it again for one more try");
        if (sportGuard.start() == hud::DrawGuard::kTripped)
            log.line("draw guard: Sport ended within 2 minutes: Sport switched off. Tick it again for one more try");
        if (gearGuard.start() == hud::DrawGuard::kTripped)
            log.line("draw guard: the drawn gear ended within 2 minutes: Large switched off. Tick it again for one more try");
    }
    if (service) {
        std::string text;
        if (readLine(NBTHUD_OPTIONS, text)) {
            if (hud::parseOptionLine(text, o, why)) log.line(("options file: " + text.substr(0, 120)).c_str());
            else log.line(("options file ignored: " + why).c_str());
        }
        o.minutes = 0;
        o.draw = exists(NBTHUD_DRAW);
        writeStatus("code=1 state=starting");
        // iDrive's own start first; a stop that comes meanwhile ends it before anything is registered
        const long long until = nowMs() + kServiceDelayMs;
        while (nowMs() < until) {
            if (g_signal || exists(kStopFile) || exists(kDisabled) || !exists(kArmed) || getppid() != parent) {
                log.line("stopped before the start");
                writeStatus("code=10 state=stopped");
                _exit(0);
            }
            usleep(250000);
            char starting[48];   // changes every second: the page takes a status line that stands still for gone
            snprintf(starting, sizeof starting, "code=1 state=starting in_s=%lld", (until - nowMs()) / 1000);
            writeStatus(starting);
        }
    }
    QueueSink out;
    hud::App app(o, out, log);
    if (service) { app.setGuard(&guard); app.setGearGuard(&gearGuard); app.setDialGuard(&dialGuard); app.setSportGuard(&sportGuard); }
    // which cluster this is: the last start's answer, and a fresh one before anything is drawn. A run by hand writes nothing
    hud::DrawGuard* const guards[] = {&guard, &gearGuard, &dialGuard, &sportGuard};
    hud::ClusterFile clusterFile(NBTHUD_HOME, NBTHUD_CLUSTER, NBTHUD_CLUSTER ".tmp", guards, 4, NBTHUD_DRAWN_BEFORE);
    const hud::Cluster stored = hud::ClusterFile::load(NBTHUD_CLUSTER);
    snprintf(line, sizeof line, "cluster at the last start: %s%s", stored.type ? hud::clusterKey(stored.type) : "not known", stored.slow ? ", on type 4" : "");
    log.line(line);
    app.recognise(stored, service && (guard.proven() || exists(NBTHUD_DRAWN_BEFORE)), service ? &clusterFile : 0);
    const long long start = nowMs(), end = o.minutes ? start + o.minutes * 60000LL : 0;
    long long lastFiles = -1, lastGear = -1, lastLever = -1, lastAsk = -1, lastStatus = -1, lastHealth = start, stoppedAt = -1;
    most::LinkState shownLink = most::kDetached;
    hud::World w;
    const char* stopWhy = 0;
    static hud::In batch[kRing];
    bool opened = false, listening = false;
    long long settled = 0;             // when a switch on has listened long enough to draw
    int shownCode = -1, shownConfirm = -1;
    hud::NavSeen navSeen;
    bool rpmByHand = false;            // --max-rpm on a run by hand goes before the page's choice
    for (int i = 1; !service && i < argc; ++i) if (!strcmp(argv[i], "--max-rpm")) rpmByHand = true;
    for (;;) {
        const long long now = nowMs();
        if (service && (lastFiles < 0 || now - lastFiles >= 500)) app.setDraw(exists(NBTHUD_DRAW));
        if (!listening && !stopWhy && (!service || app.drawing())) {
            if (!opened && !openMost(log)) {
                writeStatus("code=10 state=stopped");
                _exit(3);
            }
            opened = listening = true;
            takeIn(true);
            settled = service ? now + kSettleMs : now;
        }
        unsigned dropped = 0, qFull = 0, failed = 0;
        long long sending = 0;
        most::LinkState link;
        pthread_mutex_lock(&g_mx);
        const unsigned taken = takeAll(batch);
        link = g_link; dropped = g_dropped; qFull = g_qFull; failed = g_sendFailed; sending = g_sendingSince;
        pthread_mutex_unlock(&g_mx);
        for (unsigned i = 0; i < taken; ++i) app.take(batch[i], now);
        if (navLog.on()) {
            unsigned lost = 0;
            const unsigned n = takeHeard(heard, lost);
            for (unsigned i = 0; i < n; ++i) navLog.take(heard[i], now);
            if (lost) {
                snprintf(line, sizeof line, "navigation log: %u messages came too fast and are missing", lost);
                navFile.line(line);
            }
            navLog.step(now);
        }
        if (link != shownLink) {
            snprintf(line, sizeof line, "MOST link: %s", most::linkStateName(link));
            log.line(line);
            shownLink = link;
        }
        w.linkUp = listening && link == most::kUp;
        w.listening = listening;
        w.settling = now < settled;
        if (lastFiles < 0 || now - lastFiles >= 500) {
            lastFiles = now;
            app.setBarAck(exists(NBTHUD_BAR_ACK));   // a run by hand too
            static const char* const areas[hud::kTestCount] = {RAM3_NBTHUD_AREA "1", RAM3_NBTHUD_AREA "2", RAM3_NBTHUD_AREA "3"};
            for (int i = 0; i < hud::kTestCount; ++i) app.setTest(i, exists(areas[i]));
            const bool nav = exists(RAM3_NBTHUD_NAV);
            if (nav != navLog.on()) {
                log.line(nav ? "navigation log: ticked (nbthud-nav.log)" : "navigation log: unticked");
                navLog.set(nav, now);
                hear(nav);
            }
            const char design = firstChar(NBTHUD_GEAR);
            app.setGear(design == 'A' || design == 'B' || design == 'C' || design == 'D' ? design : 0);
            std::string full;
            if (!readLine(NBTHUD_BAR_RPM, full)) full.clear();
            if (!rpmByHand) app.setMaxRpm(hud::barRpm(full.c_str(), o.maxRpm));
            w.hmiDown = exists(kHmiDown[0]) || exists(kHmiDown[1]);
            if (!stopWhy) {
                if (g_signal) stopWhy = "a signal";
                else if (exists(kStopFile)) stopWhy = "the stop file";
                else if (exists(kUsbStop[0]) || exists(kUsbStop[1])) stopWhy = "disable_nbthud.txt on a USB stick";
                else if (end && now >= end) stopWhy = "the time limit";
                else if (service && (exists(kDisabled) || !exists(kArmed))) stopWhy = "the app was switched off";
                else if (service && getppid() != parent) stopWhy = "iDrive went away";
                else if (sending && now - sending > 5000) stopWhy = "a MOST send hung for 5 s";
            }
        }
        if (!stopWhy && qFull) stopWhy = "the send queue was full";   // at once: a command is already lost
        // as often as nbt_cluster looks, so no gear is drawn over a route's first arrow
        if (listening && (lastGear < 0 || now - lastGear >= 100)) {
            lastGear = now; w.gear = gearNumber(); w.driveMode = driveModeNumber();
            const bool fresh = phoneGuides();
            w.navActive = navSeen.take(fresh, (long long)time(NULL), now);
        }
        // D, S or M: what nbt_hud --lever was told, read and asked for only with the checkbox ticked
        if (listening && (lastLever < 0 || now - lastLever >= 200)) {
            lastLever = now;
            w.leverOn = exists(NBTHUD_LEVER);
            w.letter = 0;
            if (w.leverOn) {
                char text[96];
                hud::smallFile(RAM3_NBTHUD_LEVER, text, sizeof text);
                w.letter = hud::leverLetter(hud::parseLever(text), now);
                if (app.wantsLever() && !stopWhy && (lastAsk < 0 || now - lastAsk >= 1000)) {
                    lastAsk = now;
                    snprintf(text, sizeof text, "%lld\n", now);
                    hud::replaceSmall(RAM3_NBTHUD_LEVER_ASK, RAM3_NBTHUD_LEVER_ASK ".tmp", text);
                }
            }
        }
        w.stop = stopWhy != 0;
        // a full queue took no more: without room the last rpm would stay in the HUD. Hidden already: those go out
        if (stopWhy && qFull && app.shown()) dropWaiting();
        app.step(w, now);
        // no mark, no drawing: the switch goes too, so the page does not stay ticked beside "Off"; ticked again, one more try
        if (service && app.guardFailed() && app.drawing()) {
            unlink(NBTHUD_DRAW);   // flash that took no mark may not take this either: off for now all the same
            app.setDraw(false);
        }
        // switched off: once the fields are hidden and those commands are out, nothing is taken in any more. Area test 2
        // is undone first, which has to wait for the link or iDrive when they are down
        if (service && listening && !app.drawing() && !stopWhy && !out.waiting() && !app.framesToRestore()) {
            listening = false;
            takeIn(false);
            log.line("off: no messages are taken in");
        }
        if (service && guard.tick(app.state() == hud::App::kDrawing, now))
            log.line("draw guard: 2 minutes of drawing, proven for this install");
        if (service && gearGuard.tick(app.gearDrawn(), now))
            log.line("draw guard: 2 minutes of the drawn gear, proven for this install");
        if (service && dialGuard.tick(app.dialDrawn(), now))
            log.line("draw guard: 2 minutes of the rpm dial, proven for this install");
        if (service && sportGuard.tick(app.sportDrawn(), now))
            log.line("draw guard: 2 minutes of Sport, proven for this install");
        if (lastStatus < 0 || now - lastStatus >= 2000 || app.code() != shownCode || app.confirm() != shownConfirm) {   // the page shows a change at once
            lastStatus = now;
            shownCode = app.code(); shownConfirm = app.confirm();
            char extra[96];
            snprintf(extra, sizeof extra, " up_s=%lld dropped=%u send_failed=%u", (now - start) / 1000, dropped, failed);
            writeStatus(app.status(now) + extra);
        }
        if (listening && now - lastHealth >= 60000) {
            lastHealth = now;
            const most::ClientStats s = g_most.stats();
            snprintf(line, sizeof line, "MOST %u messages, %u routed, %u bad; ring dropped %u; sends failed %u", s.msgs,
                     s.routed, s.bad, dropped, failed);
            log.line(line);
        }
        if (app.state() == hud::App::kStopped) {
            if (stoppedAt < 0) {
                stoppedAt = now;
                snprintf(line, sizeof line, "stopping: %s", stopWhy ? stopWhy : "?");
                log.line(line);
            }
            pthread_mutex_lock(&g_mx);
            const bool idle = !g_qCount && !g_sendingSince;
            pthread_mutex_unlock(&g_mx);
            if (idle || now - stoppedAt > 3000) {   // the hide commands out, or given up on after 3 s
                writeStatus(app.status(now));
                log.line(idle ? "nbt_hud end" : "nbt_hud end (some commands were still waiting)");
                _exit(0);
            }
        }
        usleep(listening ? 20000 : 200000);
    }
}
