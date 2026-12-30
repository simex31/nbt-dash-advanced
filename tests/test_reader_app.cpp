// SPDX-License-Identifier: GPL-3.0-only
// The head-unit reader's loop (apps/nbt-dash/reader/app.hpp) on a PC, in simulated time, against the pretend cars,
// with real files under a temporary folder. Checks what the page relies on and the resource rules: no request
// without a fresh want, never two in flight, records written whole, exits on idle, kill file, broken link and a
// blocked send, a capped log, and no file descriptor left open.
#include "apps/nbt-dash/reader/app.hpp"
#include "apps/nbt-dash/reader/host_link.hpp"
#include <dirent.h>
#include <stdlib.h>

using namespace dash;

static unsigned checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static void run(const std::string& cmd) { if (system(cmd.c_str()) != 0) { printf("command failed: %s\n", cmd.c_str()); exit(1); } }

static unsigned openFds() {
    unsigned n = 0;
    DIR* d = opendir("/proc/self/fd");
    if (!d) return 0;
    while (readdir(d)) ++n;
    closedir(d);
    return n;
}

struct Rig {
    std::string root;
    ReaderPaths paths;
    LogFile log, probe_log;
    long long now;
    FakeCar car;
    HostLink link;
    ReaderApp* app;
    unsigned scan;

    explicit Rig(const char* car_name, const char* car_cfg = 0, bool probe = false)
        : root(makeRoot()), paths(root), log(root + "/fs/ram3/nbtdash-reader.log", 4096),
          probe_log(root + "/fs/ram3/nbtdash-probe.log"), now(1000), link(car, now), app(0), scan(0) {
        sampleCar(car_name, car);
        run("mkdir -p " + root + "/fs/ram3 " + root + "/fs/usb0 " + root + "/fs/usb1 " + paths.home);
        run("cp profiles/*.cfg " + paths.home + "/");
        if (car_cfg) replaceFile(paths.home + "/car.cfg", car_cfg);
        app = new ReaderApp(paths, link, log, now, probe ? &probe_log : 0);
    }
    ~Rig() { delete app; run("rm -rf " + root); }

    static std::string makeRoot() {
        char tmpl[] = "/tmp/nbtdash-reader-XXXXXX";
        const char* d = mkdtemp(tmpl);
        if (!d) exit(1);
        return d;
    }

    void want(unsigned mask = 0xFFFF) {
        char line[64];
        snprintf(line, sizeof line, "W1 %lld %u %u\n", now, mask, scan);
        replaceFile(paths.want, line);
    }

    // simulated ms; the page refreshes the want file every 100 ms while asking
    int drive(long long ms, bool asking = true, unsigned mask = 0xFFFF) {
        const long long end = now + ms;
        int code = kRunning;
        while (now < end && code == kRunning) {
            if (asking && now % 100 == 0) want(mask);
            code = app->step(now);
            now += 5;
        }
        return code;
    }

    std::string file(const std::string& path) { std::string s; readSmall(path, 65536, s); return s; }
};

static void testDiesel() {
    const unsigned fds = openFds();
    Rig r("f15-30d");
    CHECK(r.drive(2000, false) == kRunning);           // no want file: nothing happens
    CHECK(r.car.requests == 0);
    CHECK(r.link.starts() == 0);
    CHECK(r.drive(6000) == kRunning);
    CHECK(r.app->phase() == ReaderApp::kRead);
    const std::string car = r.file(r.paths.car);
    CHECK(car.find("I1 12 known 0F1EF0 D73N57E0 engine-dde7-n57.cfg\n") == 0);
    CHECK(car.find("I1 18 known") != std::string::npos);
    const std::string values = r.file(r.paths.values);
    CHECK(values.compare(0, 3, "V1 ") == 0 && values[values.size() - 1] == '\n');
    CHECK(r.car.forbidden == 0);
    // a fault scan when the page raises the scan id
    r.scan = 1;
    CHECK(r.drive(6000) == kRunning);
    const std::string faults = r.file(r.paths.faults);
    CHECK(faults.compare(0, 5, "F1 1 ") == 0);
    CHECK(faults.find("U 12 read") != std::string::npos);
    // the page stops asking: no request after its last want goes stale, exit after 10 s
    const unsigned before = r.car.requests;
    CHECK(r.drive(600, false) == kRunning);
    const unsigned at_stale = r.car.requests;
    CHECK(at_stale - before <= 3);                    // at most what was already due in the last 500 ms
    r.drive(9000, false);
    CHECK(r.car.requests == at_stale);
    CHECK(r.drive(2000, false) == kExitIdle);
    CHECK(r.car.requests == at_stale);
    // the log stayed small and has no frame lines
    const std::string log = r.file(r.root + "/fs/ram3/nbtdash-reader.log");
    CHECK(!log.empty() && log.size() <= 4096);
    CHECK(log.find(" 63 F0") == std::string::npos && log.find("63F0") == std::string::npos);
    // the first reading of each value, once
    const size_t first = log.find("first reading: boost_abs 12 4841 = ");
    CHECK(first != std::string::npos && log.find("first reading: boost_abs", first + 1) == std::string::npos);
    CHECK(log.find("idle: the page stopped asking") != std::string::npos);
    CHECK(log.find("dtc-texts.txt missing") != std::string::npos);   // no table here: codes without texts
    CHECK(faults.find("\nD A1B2C3 28\n") != std::string::npos);
    (void)fds;
}

// the table installed next to the profiles: the fault record carries each code's description
static void testFaultTexts() {
    Rig r("f15-30d");
    replaceFile(r.paths.home + "/dtc-texts.txt", "# test\nC 12 A1B2C3|Boost pressure too low\nC 18 4F5A61|Gearbox oil\n");
    r.scan = 1;
    CHECK(r.drive(12000) == kRunning);
    const std::string faults = r.file(r.paths.faults);
    CHECK(faults.compare(0, 5, "F1 1 ") == 0);
    CHECK(faults.find("\nD A1B2C3 28 Boost pressure too low\n") != std::string::npos);
    CHECK(faults.find("\nD 0D1E2F 89\n") != std::string::npos);    // not in the table
    CHECK(r.file(r.root + "/fs/ram3/nbtdash-reader.log").find("dtc-texts.txt missing") == std::string::npos);
}

static void testNoLeaks() {
    const unsigned fds = openFds();
    {
        Rig r("f10-520d");
        r.scan = 1;
        CHECK(r.drive(20000) == kRunning);
        CHECK(r.app->phase() == ReaderApp::kRead);
    }
    CHECK(openFds() == fds);                           // every file was closed again
}

static void testPausesWhileHmiDown() {
    Rig r("f30-328i");
    CHECK(r.drive(4000) == kRunning);
    replaceFile(r.paths.hmi_down[0], "1\n");
    r.drive(300);
    const unsigned n = r.car.requests;
    CHECK(r.drive(3000) == kRunning);
    CHECK(r.car.requests == n);                        // asked, but iDrive is down: silence
    unlink(r.paths.hmi_down[0].c_str());
    CHECK(r.drive(2000) == kRunning);
    CHECK(r.car.requests > n);
}

static void testKillFile() {
    Rig r("f15-30d");
    CHECK(r.drive(3000) == kRunning);
    replaceFile(r.root + "/fs/usb1/disable_aacp.txt", "");
    CHECK(r.drive(1500) == kExitKilled);
    Rig r2("f15-30d");
    replaceFile(r2.root + "/fs/usb0/disable_nbtdash.txt", "");
    CHECK(r2.drive(500) == kExitKilled);
    CHECK(r2.car.requests == 0 && r2.link.starts() == 0);
}

// BimmerConnect Lite's kill file and iDrive-down marker count as nbt-aacp's do
static void testLiteFiles() {
    Rig r("f30-328i");
    CHECK(r.drive(4000) == kRunning);
    replaceFile(r.paths.hmi_down[1], "1\n");
    CHECK(r.paths.hmi_down[1] == r.root + "/fs/ram3/bcl-hmi-down");
    r.drive(300);
    const unsigned n = r.car.requests;
    CHECK(r.drive(2000) == kRunning);
    CHECK(r.car.requests == n);
    unlink(r.paths.hmi_down[1].c_str());
    replaceFile(r.root + "/fs/usb0/disable_bimmerconnectlite.txt", "");
    CHECK(r.drive(1500) == kExitKilled);
}

// a fault scan only for a scan id from the fault screen: a new reader on the dashboard (scan 0) does not scan, and the
// dashboard's 0 after a scan does not ask for another
static void testScanOnlyWhenAsked() {
    Rig r("f15-30d");
    CHECK(r.drive(8000) == kRunning && r.app->phase() == ReaderApp::kRead);
    CHECK(r.app->reader()->scanDone() == 0 && !r.app->reader()->faults(0).dtcs.size());
    CHECK(r.file(r.paths.faults).compare(0, 5, "F1 0 ") == 0);
    r.scan = 3;                                        // the fault screen opens
    CHECK(r.drive(6000, true, 0) == kRunning);
    CHECK(r.app->reader()->scanDone() == 3);
    const unsigned after = r.car.scans;
    r.scan = 0;                                        // back on the dashboard
    CHECK(r.drive(6000) == kRunning);
    CHECK(r.car.scans == after);
}

// the MOST server never answers the registration: the next start tries the next lower minor version
static void testVersionFallback() {
    Rig r("f15-30d");
    CHECK(mostMinor(r.paths.most_minor) == 3);         // 4.3 without a file: 4.3 and 4.4 servers take it
    replaceFile(r.paths.most_minor, "x\n");
    CHECK(mostMinor(r.paths.most_minor) == 3);
    replaceFile(r.paths.most_minor, "5\n");
    CHECK(mostMinor(r.paths.most_minor) == 3);
    unlink(r.paths.most_minor.c_str());
    r.link.never_ready = true;
    r.link.never_registered = true;
    CHECK(r.drive(9000) == kExitLink);
    CHECK(r.file(r.paths.most_minor) == "2\n" && mostMinor(r.paths.most_minor) == 2);
    Rig r2("f15-30d");
    r2.link.never_ready = r2.link.never_registered = true;
    replaceFile(r2.paths.most_minor, "0\n");
    CHECK(r2.drive(9000) == kExitLink);
    CHECK(mostMinor(r2.paths.most_minor) == 4);        // after 4.0 it goes on at 4.4
    Rig r3("f15-30d");
    r3.link.never_ready = true;                        // registered, but no tunnel: the version is kept
    CHECK(r3.drive(9000) == kExitLink);
    CHECK(!present(r3.paths.most_minor));
}

static void testNoTunnel() {
    Rig r("f15-30d");
    r.link.never_ready = true;
    CHECK(r.drive(9000) == kExitLink);
    CHECK(r.car.requests == 0);
}

static void testBlockedSend() {
    Rig r("f15-30d");
    r.link.stall_sends = true;
    CHECK(r.drive(7000) == kExitExchange);             // the reader gives up rather than send a second request
    CHECK(r.car.requests == 1);
}

static void testUnknownCarAndForced() {
    Rig r("unknown");
    CHECK(r.drive(12000) == kRunning);
    CHECK(r.file(r.paths.car).find("engine-generic.cfg") != std::string::npos);
    Rig f("f15-30d", "engine engine-dde7-n47.cfg\n");
    CHECK(f.drive(6000) == kRunning);
    CHECK(f.file(f.paths.car).find("engine-dde7-n47.cfg") != std::string::npos);
    Rig bad("f15-30d", "engine ../../../etc/passwd\n");
    CHECK(bad.drive(9000) == kExitProfile);
}

// on MOST the answer can arrive before the send returns (F10): the reader must take it and carry on
static void testAnswerBeforeSendReturns() {
    Rig r("f15-30d");
    r.link.send_ms = 150;
    r.scan = 1;
    CHECK(r.drive(15000) == kRunning);
    CHECK(r.app->phase() == ReaderApp::kRead);
    CHECK(r.file(r.paths.faults).compare(0, 5, "F1 1 ") == 0);
    CHECK(r.car.forbidden == 0);
}

// the first read in a car: no page, no want file; every value once, one scan, every frame logged, then it leaves
static void testProbe() {
    Rig r("f15-30d", 0, true);
    const int code = r.drive(30000, false);
    CHECK(code == kExitIdle);
    CHECK(r.now < 1000 + 20000);
    const std::string log = r.file(r.root + "/fs/ram3/nbtdash-probe.log");
    CHECK(log.find("-> 63 F0 31 01 0F 0B 12 00 03 22 F1 50") != std::string::npos);   // who are you, engine
    CHECK(log.find("-> 63 F0 31 01 0F 0B 18 00 04 19 02 0C") == std::string::npos);  // the scan: 19 02 0C is 3 bytes
    CHECK(log.find("-> 63 F0 31 01 0F 0B 18 00 03 19 02 0C") != std::string::npos);
    CHECK(log.find("<- F0 63 71 01 0F 0B 12") != std::string::npos);
    CHECK(log.find("probe: every value tried once") != std::string::npos);
    CHECK(r.file(r.paths.faults).compare(0, 5, "F1 1 ") == 0);
    CHECK(r.car.forbidden == 0);
    Rig silent("f15-30d", 0, true);
    silent.link.never_ready = true;
    CHECK(silent.drive(30000, false) == kExitLink);
}

// an answer lost while the units are asked who they are, and one lost in the drive: the right files, no lost unit
static void testLostAnswers() {
    Rig r("f15-30d");
    r.car.units[0x12].lose = r.car.units[0x18].lose = 1;
    CHECK(r.drive(12000) == kRunning && r.app->phase() == ReaderApp::kRead);
    const std::string car = r.file(r.paths.car);
    CHECK(car.find("I1 12 known 0F1EF0 D73N57E0 engine-dde7-n57.cfg\n") == 0 && car.find("I1 18 known") != std::string::npos);
    r.car.units[0x12].lose = 1;
    CHECK(r.drive(15000) == kRunning);
    CHECK(r.app->reader()->lost() == 1 && !r.app->reader()->silent(0x12));
    CHECK(r.app->reader()->value(0).time_ms > r.now - 5000);
    r.car.units[0x12].silent = true;                   // heard by the identity run: not given up on, nor the run ended
    r.car.units[0x18].silent = true;
    CHECK(r.drive(120000) == kRunning && !r.app->reader()->silent(0x12) && !r.app->reader()->silent(0x18));
    CHECK(r.car.forbidden == 0);
}

// the page opened before the ignition came on: the reader stays, and finds the car once its units wake up
static void testAsleep() {
    Rig r("f15-30d");
    r.car.units[0x12].silent = r.car.units[0x18].silent = true;
    r.scan = 1;                                        // the fault screen is open
    CHECK(r.drive(240000) == kRunning);
    CHECK(r.file(r.paths.car).find("I1 12 silent") == 0);
    CHECK(r.app->sends() < 60);                        // asked with rests
    r.car.units[0x12].silent = r.car.units[0x18].silent = false;
    CHECK(r.drive(45000) == kRunning);
    CHECK(r.file(r.paths.car).find("I1 12 known 0F1EF0 D73N57E0 engine-dde7-n57.cfg\n") == 0);
    CHECK(r.app->reader() && r.app->reader()->value(0).time_ms > r.now - 5000);
    CHECK(r.file(r.paths.faults).find("F1 1 ") == 0 && r.file(r.paths.faults).find("U 12 read") != std::string::npos);
    CHECK(r.car.forbidden == 0);
}

// one unit wakes while the other has just been given up on: the missing one is asked again
static void testHalfAwake() {
    for (unsigned late = 0; late < 2; ++late) {
        Rig r("f15-30d");
        r.car.units[0x12].silent = r.car.units[0x18].silent = true;
        CHECK(r.drive(30000) == kRunning);
        r.car.units[late ? 0x12 : 0x18].silent = false;
        CHECK(r.drive(30000) == kRunning);
        r.car.units[late ? 0x18 : 0x12].silent = false;
        CHECK(r.drive(45000) == kRunning);
        const std::string car = r.file(r.paths.car);
        CHECK(car.find("I1 12 known") == 0 && car.find("I1 18 known") != std::string::npos);
    }
    Rig manual("f15-30d");                             // no gearbox unit: not asked for again
    manual.car.units[0x18].silent = true;
    CHECK(manual.drive(60000) == kRunning);
    CHECK(manual.file(manual.root + "/fs/ram3/nbtdash-reader.log").find("asking again") == std::string::npos);
}

// asking again who the units are neither makes a fault scan the screen does not ask for, nor throws away the last list
static void testAskAgainKeepsFaults() {
    {
        Rig r("f15-30d");
        r.car.units[0x12].silent = r.car.units[0x18].silent = true;
        r.scan = 1;                                    // the fault screen opens before the ignition is on
        CHECK(r.drive(20000) == kRunning);
        r.scan = 0;                                    // and is left for the dashboard
        const unsigned before = r.car.scans;
        r.car.units[0x12].silent = r.car.units[0x18].silent = false;
        CHECK(r.drive(45000) == kRunning);
        CHECK(r.app->reader() && r.app->reader()->value(0).time_ms > 0);
        CHECK(r.car.scans == before && r.app->reader()->scanDone() == 0);
    }
    Rig r("f15-30d");
    r.car.units[0x12].silent = true;                   // only the gearbox: its list is read
    r.scan = 1;
    CHECK(r.drive(18000) == kRunning);
    CHECK(r.file(r.paths.faults).compare(0, 5, "F1 1 ") == 0);
    r.scan = 0;
    const unsigned scans = r.car.scans;
    CHECK(r.drive(60000) == kRunning);
    CHECK(r.file(r.root + "/fs/ram3/nbtdash-reader.log").find("asking again") != std::string::npos);
    CHECK(r.file(r.paths.faults).compare(0, 5, "F1 1 ") == 0 && r.car.scans == scans);
}

// iDrive goes down for a while (at most 10 s, or the reader leaves) just when the units are to be asked again: the
// time nobody was asked does not count as an answer
static void testAsleepAndPaused() {
    for (long long from = 14000; from <= 30000; from += 2000) {
        Rig r("f15-30d");
        r.car.units[0x12].silent = r.car.units[0x18].silent = true;
        CHECK(r.drive(from) == kRunning);
        replaceFile(r.paths.hmi_down[0], "1\n");
        CHECK(r.drive(9500) == kRunning);
        r.car.units[0x12].silent = r.car.units[0x18].silent = false;
        unlink(r.paths.hmi_down[0].c_str());
        CHECK(r.drive(45000) == kRunning);
        const std::string car = r.file(r.paths.car);
        CHECK(car.find("I1 12 known") == 0 && car.find("I1 18 known") != std::string::npos);
    }
}

static void testBadWant() {
    Rig r("f15-30d");
    replaceFile(r.paths.want, "W1 garbage\n");
    CHECK(r.drive(300, false) == kExitWant);
}

int main() {
    testDiesel();
    testFaultTexts();
    testNoLeaks();
    testPausesWhileHmiDown();
    testKillFile();
    testNoTunnel();
    testLiteFiles();
    testScanOnlyWhenAsked();
    testVersionFallback();
    testBlockedSend();
    testUnknownCarAndForced();
    testAnswerBeforeSendReturns();
    testProbe();
    testLostAnswers();
    testAsleep();
    testHalfAwake();
    testAskAgainKeepsFaults();
    testAsleepAndPaused();
    testBadWant();
    printf("%u reader checks, %u failed\n", checks, failed);
    return failed ? 1 : 0;
}
