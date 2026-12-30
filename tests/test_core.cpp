// SPDX-License-Identifier: GPL-3.0-only
// PC tests of the reader logic against the pretend cars. No BMW files, no QNX. Run from the repository root:
//   g++ -std=c++11 -Wall -Wextra -Werror -I. tests/test_core.cpp -o test_core && ./test_core
#include "core/demand.hpp"
#include "platform/idrive/startup_guard.hpp"
#include "core/lock.hpp"
#include "core/logfile.hpp"
#include "core/records.hpp"
#include "core/route.hpp"
#include "sim/drive.hpp"
#include <sys/wait.h>

using namespace dash;

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static Bytes B(const char* hexText) {
    Bytes b;
    unsigned v;
    int n;
    while (sscanf(hexText, " %2x%n", &v, &n) == 1) { b.push_back(uint8_t(v)); hexText += n; }
    return b;
}

static Profile profileOf(const char* text) {
    Profile p;
    char line[256];
    const char* s = text;
    while (*s) {
        size_t n = strcspn(s, "\n");
        memcpy(line, s, n); line[n] = 0;
        CHECK(p.parseLine(line));
        s += n + (s[n] ? 1 : 0);
    }
    return p;
}

static FakeCar carNamed(const char* name) {
    FakeCar car;
    CHECK(sampleCar(name, car));
    return car;
}

static unsigned count(const Drive& d, const Bytes& frame) {
    unsigned n = 0;
    for (size_t i = 0; i < d.sent.size(); ++i) if (d.sent[i].second == frame) ++n;
    return n;
}

static void testTunnel() {
    CHECK(wrap(0x12, B("22 42 05")) == B("63 F0 31 01 0F 0B 12 00 03 22 42 05"));
    CHECK(wrap(0x12, B("14 FF FF FF")).empty());        // clear fault memory: never
    CHECK(wrap(0x12, B("04")).empty());                 // OBD clear: never
    CHECK(wrap(0x12, B("10 03")).empty());              // session change
    CHECK(wrap(0x12, B("31 01 0F 0B")).empty());        // routine
    CHECK(wrap(0x12, B("2E F1 90 00")).empty());        // write
    CHECK(wrap(0x12, B("2F 60 00 03")).empty());        // IO control
    CHECK(wrap(0x12, B("11 01")).empty());              // reset
    CHECK(wrap(0x12, B("19 04 A1 B2 C3 FF")).empty());  // only 19 02
    CHECK(wrap(0x12, B("2C 01 F3 04 44 BE 01 02")).empty());
    CHECK(wrap(0x12, B("2C 01 F3 03 44 BE 00 02")).empty());   // field positions count from 1
    CHECK(!wrap(0x12, B("2C 01 F3 03 44 BE 01 02")).empty());
    CHECK(wrap(0x12, B("22 42")).empty());
    CHECK(wrap(0x12, B("01 0B 33")).empty());
    CHECK(!wrap(0x12, B("19 02 0C")).empty());
    CHECK(!wrap(0x12, B("2C 03 F3 03")).empty());
    CHECK(!wrap(0x12, B("01 0B")).empty());
    CHECK(!wrap(0x12, B("22 F1 50")).empty());
    CHECK(wrap(0, B("22 42 05")).empty());

    Answer a = unwrap(&B("F0 63 71 01 0F 0B 18 00 05 62 DA 12 00 78")[0], 14);
    CHECK(a.kind == Answer::kReply && a.unit == 0x18 && a.uds == B("62 DA 12 00 78"));
    a = unwrap(&B("F0 63 7F 31 22")[0], 5);
    CHECK(a.kind == Answer::kHuRefusal && a.nrc == 0x22);
    a = unwrap(&B("F0 63 71 01 0F 0B 18 00 06 62 DA 12 00 78")[0], 14);   // length does not match
    CHECK(a.kind == Answer::kBad);
    unsigned nrc;
    CHECK(classify(0x22, B("7F 22 78"), nrc) == kPending && nrc == 0x78);
    CHECK(classify(0x22, B("7F 22 31"), nrc) == kNegative && nrc == 0x31);
    CHECK(classify(0x22, B("7F 19 31"), nrc) == kMalformed);
    CHECK(classify(0x19, B("59 02 FF"), nrc) == kPositive);
    CHECK(classify(0x01, B("41 0B 23"), nrc) == kPositive);
}

static void testDtcs() {
    std::vector<Dtc> d;
    bool cut;
    CHECK(parseDtcs(B("59 02 FF"), d, cut) && d.empty());
    CHECK(parseDtcs(B("59 02 FF 12 03 08 09 00 00 00 00 4F 5A 61 04"), d, cut) && d.size() == 2 && !cut);
    CHECK(d[0].code == 0x120308 && d[0].active() && d[0].stored() && !d[0].pending());
    CHECK(d[1].code == 0x4F5A61 && d[1].pending() && !d[1].active());
    CHECK(!parseDtcs(B("59 02 FF 12 03 08"), d, cut));
    CHECK(!parseDtcs(B("59 01 FF 00 02"), d, cut));
    Bytes many = B("59 02 FF");
    for (unsigned i = 1; i <= 70; ++i) { Bytes e = be(i, 3); many.insert(many.end(), e.begin(), e.end()); many.push_back(8); }
    CHECK(parseDtcs(many, d, cut) && d.size() == size_t(kMaxDtcs) && cut);
    char text[7];
    formatCode(0x0D1E2F, text);
    CHECK(!strcmp(text, "0D1E2F"));
}

static void testProfiles() {
    const char* engines[] = {"engine-dde7-n57.cfg", "engine-dde7-n47.cfg", "engine-dde7-bx7.cfg", "engine-mevd172.cfg",
                             "engine-mevd1724.cfg", "engine-msd87.cfg", "engine-v8-twin.cfg", "engine-s55.cfg",
                             "engine-generic.cfg"};
    const char* gearboxes[] = {"gearbox-zf8hp.cfg", "gearbox-dkg.cfg", "gearbox-generic.cfg"};
    for (unsigned e = 0; e < sizeof engines / sizeof *engines; ++e)
        for (unsigned g = 0; g < sizeof gearboxes / sizeof *gearboxes; ++g) {
            Profile p;
            const bool ok = p.load((std::string("profiles/") + engines[e]).c_str()) &&
                            p.append((std::string("profiles/") + gearboxes[g]).c_str());
            CHECK(ok);
            if (!ok) printf("  %s + %s\n", engines[e], gearboxes[g]);
            CHECK(p.hasFaultUnit(0x12) && p.hasFaultUnit(0x18));
            for (unsigned i = 0; i < p.fault_count; ++i) CHECK(p.faults[i].mask == 0x0C);
        }
    Catalog c;
    CHECK(c.load("profiles/index.cfg"));
    for (size_t i = 0; i < c.entries.size(); ++i) {   // every file the catalog names exists and parses
        if (c.entries[i].profile == "-") continue;
        Profile p;
        CHECK(p.load(("profiles/" + c.entries[i].profile).c_str()));
    }
    CHECK(c.find(0x12, 0x0F1EF0) && c.find(0x12, 0x0F1EF0)->sgbd == "D73N57E0");
    CHECK(c.find(0x18, 0x0F14B8) && c.find(0x18, 0x0F14B8)->profile == "gearbox-zf8hp.cfg");
    CHECK(!c.parseLine("sgbd 12 0F0001 X ../etc/passwd"));   // only plain names next to index.cfg
    CHECK(!c.parseLine("sgbd 12 0F1EF0 D73N57E0 engine-dde7-n57.cfg"));   // duplicate

    Profile p;
    CHECK(!p.parseLine("value x 12 direct 0000 0 2 u 1 0 0 9 1000"));    // DID 0
    CHECK(!p.parseLine("value x 12 write 4205 0 2 u 1 0 0 9 1000"));     // unknown method
    CHECK(!p.parseLine("value x 12 direct 4205 0 2 u 1 0 0 9 100"));     // faster than the tunnel allows
    CHECK(!p.parseLine("value x 12 obd 100 0 1 u 1 0 0 9 1000"));        // a PID is one byte
    CHECK(!p.parseLine("faults 12 00 engine"));
    CHECK(p.parseLine("# comment") && p.parseLine("   "));
    int tenths = 0;
    unsigned raw = 0;
    const Profile t = profileOf("value t 18 direct DA12 0 2 u 1 -48 -40 215 3000");
    CHECK(t.values[0].decode(&B("00 78")[0], 2, tenths, raw) && tenths == 720 && raw == 0x78);
    CHECK(!t.values[0].decode(&B("01 78")[0], 2, tenths, raw));   // 328 C: outside the range
    const Profile s = profileOf("value t 12 direct 586F 0 2 s 0.001 0 -5 12 2000");
    CHECK(s.values[0].decode(&B("FF 38")[0], 2, tenths, raw) && tenths == -2);   // -0.2 bar
}

static const char* kN55 =
    "value gear 18 direct DA2E 0 2 u 1 0 0 9 1000\n"
    "value gear_oil 18 direct DA12 0 2 u 1 -48 -40 215 3000\n"
    "value intake 12 direct 580F 0 1 u 0.75 -48 -40 143 1000\n"
    "faults 12 0C engine\n"
    "faults 18 0C gearbox";

static void testValues() {
    Profile p = profileOf(kN55);
    FakeCar car = carNamed("f15-50i");
    Reader r(p);
    Drive d(r, car);
    r.want(7, 0);
    d.runUntil(6000);
    CHECK(r.ok() && !d.overlap && car.forbidden == 0);
    CHECK(r.value(0).time_ms && r.value(0).tenths == 30);    // gear 3
    CHECK(r.value(1).tenths == 720);                         // 72 C
    CHECK(r.value(2).tenths == 278);                         // 27.8 C
    // at least 250 ms between an answer and the next request (answers come 60 ms after a request here)
    for (size_t i = 1; i < d.sent.size(); ++i) CHECK(d.sent[i].first - d.sent[i - 1].first >= 60 + kGapMs);
    const unsigned gear = count(d, wrap(0x18, B("22 DA 2E"))), oil = count(d, wrap(0x18, B("22 DA 12")));
    CHECK(gear >= 5 && gear <= 7);   // every second
    CHECK(oil >= 2 && oil <= 3);     // every 3 s
}

static void testDynamicAndObd() {
    Profile p = profileOf("value boost_abs 12 dyn 4841 0 2 u 0.091554 0 500 4500 1000\n"
                          "value gear_oil_dde 12 dyn 4F7B 0 1 u 1 -40 -39 180 5000");
    FakeCar car = carNamed("f15-30d");
    Reader r(p);
    Drive d(r, car);
    r.want(3, 0);
    d.runUntil(2000);
    CHECK(r.ok() && d.sent.size() >= 6);
    CHECK(d.sent[0].second == wrap(0x12, B("2C 03 F3 03")));
    CHECK(d.sent[1].second == wrap(0x12, B("2C 01 F3 03 48 41 01 02")));
    CHECK(d.sent[2].second == wrap(0x12, B("22 F3 03")));
    CHECK(d.sent[4].second == wrap(0x12, B("2C 01 F3 03 4F 7B 01 01")));
    CHECK(r.value(0).tenths == 11180);   // 1118 hPa
    CHECK(r.value(1).tenths == 710);     // 71 C
    CHECK(count(d, wrap(0x12, B("22 48 41"))) == 0);   // this DDE refuses plain reads: never tried

    Profile o = profileOf("value boost_abs 12 obd 0B 0 1 u 10 0 100 2550 1000");
    FakeCar petrol = carNamed("f30-328i");
    Reader ro(o);
    Drive dd(ro, petrol);
    ro.want(1, 0);
    dd.runUntil(500);
    CHECK(ro.ok() && dd.sent[0].second == wrap(0x12, B("01 0B")) && ro.value(0).tenths == 3500);
}

static void testScan() {
    Profile p = profileOf(kN55);
    FakeCar car = carNamed("f15-50i");
    car.units[0x18].busy = 2;          // the gearbox says "busy" twice first
    Reader r(p);
    Drive d(r, car);
    r.want(7, 0);
    d.runUntil(1500);
    r.want(7, 1);                      // the page asks for a scan
    d.runUntil(4000);
    CHECK(r.ok() && r.scanDone() == 1);
    CHECK(r.faults(0).state == FaultResult::kRead && r.faults(0).dtcs.size() == 2);
    CHECK(r.faults(1).state == FaultResult::kRead && r.faults(1).dtcs.size() == 1 && r.faults(1).dtcs[0].code == 0x4F5A61);
    CHECK(count(d, wrap(0x12, B("19 02 0C"))) == 1 && count(d, wrap(0x18, B("19 02 0C"))) == 1);   // once each
    const std::string text = formatFaults(r, p);
    CHECK(text.find("U 12 read 00 0 2\nD A1B2C3 28\nD 0D1E2F 89\n") != std::string::npos);
    CHECK(text.find("U 18 read 00 0 1\nD 4F5A61 04\n") != std::string::npos);
    // with descriptions: each code that the table has gets its text on its D line, the others stay bare
    DtcTexts texts;
    texts[dtcKey(0x12, 0xA1B2C3)] = "Boost pressure too low";
    texts[dtcKey(0x18, 0x4F5A61)] = "";
    const std::string with = formatFaults(r, p, &texts);
    CHECK(with.find("D A1B2C3 28 Boost pressure too low\nD 0D1E2F 89\n") != std::string::npos);
    CHECK(with.find("D 4F5A61 04\n") != std::string::npos);

    FakeCar refusing = carNamed("f15-50i");
    refusing.units[0x18].dtc_nrc = 0x22;
    Reader rr(p);
    Drive dr(rr, refusing);
    rr.want(0, 1);
    dr.runUntil(3000);
    CHECK(rr.ok() && rr.faults(1).state == FaultResult::kRefused && rr.faults(1).nrc == 0x22);
    CHECK(formatFaults(rr, p).find("U 18 refused 22 0 0\n") != std::string::npos);
}

static void testSilentUnits() {
    Profile p = profileOf(kN55);
    // a manual car: nothing at 0x18. The gearbox is asked twice, then given up; the engine goes on.
    FakeCar manual = carNamed("f30-328i");
    Reader r(p);
    Drive d(r, manual);
    r.want(7, 1);
    d.runUntil(10000);
    CHECK(r.ok() && r.silent(0x18) && !r.silent(0x12));
    CHECK(r.faults(1).state == FaultResult::kSilent && r.faults(0).state == FaultResult::kRead);
    CHECK(r.value(2).time_ms > 5000);   // the engine value keeps coming
    unsigned toGearbox = 0;
    for (size_t i = 0; i < d.sent.size(); ++i) if (d.sent[i].second[6] == 0x18) ++toGearbox;
    CHECK(toGearbox == 2);
    // a late answer from the silent unit is ignored, it does not end the session
    const Bytes late = FakeCar::reply(0x18, B("62 DA 2E 00 03"));
    r.receive(&late[0], late.size(), d.now_ms);
    CHECK(r.ok());
    // a unit known silent from the identity run is not asked at all
    Reader r2(p);
    r2.markSilent(0x18);
    Drive d2(r2, manual);
    r2.want(7, 1);
    d2.runUntil(3000);
    unsigned again = 0;
    for (size_t i = 0; i < d2.sent.size(); ++i) if (d2.sent[i].second[6] == 0x18) ++again;
    CHECK(r2.ok() && again == 0 && r2.faults(1).state == FaultResult::kSilent && r2.scanDone() == 1);
}

static unsigned toUnit(const Drive& d, unsigned unit, long long from_ms = 0) {
    unsigned n = 0;
    for (size_t i = 0; i < d.sent.size(); ++i) if (d.sent[i].first >= from_ms && d.sent[i].second[6] == unit) ++n;
    return n;
}

// a lost answer costs a few seconds, not the unit
static void testLostAnswers() {
    Profile p = profileOf(kN55);
    {   // one engine answer lost in the middle of the drive: the value is back within seconds
        FakeCar car = carNamed("f15-50i");
        Reader r(p);
        Drive d(r, car);
        r.want(7, 0);
        d.runUntil(4000);
        car.units[0x12].lose = 1;
        d.runUntil(12000);
        CHECK(r.ok() && r.lost() == 1 && !r.silent(0x12) && !d.overlap);
        CHECK(r.value(2).time_ms > 10500 && r.value(2).misses == 0);
        CHECK(r.value(0).time_ms > 10500);              // the gearbox never stopped
    }
    {   // the very first answer lost: asked again, not taken for a car without that unit
        FakeCar car = carNamed("f15-50i");
        car.units[0x12].lose = car.units[0x18].lose = 1;
        Reader r(p);
        Drive d(r, car);
        r.want(7, 0);
        d.runUntil(9000);
        CHECK(r.ok() && !r.silent(0x12) && !r.silent(0x18) && r.value(2).time_ms && r.value(0).time_ms);
    }
    {   // a unit that was there goes quiet for minutes: asked ever less often, and picked up again
        FakeCar car = carNamed("f15-50i");
        Reader r(p);
        Drive d(r, car);
        r.want(7, 0);
        d.runUntil(3000);
        car.units[0x12].silent = true;
        d.runUntil(243000);
        CHECK(r.ok() && !r.silent(0x12) && !r.allSilent());
        CHECK(toUnit(d, 0x12, 3000) >= 4 && toUnit(d, 0x12, 3000) <= 8);
        car.units[0x12].silent = false;
        d.runUntil(243000 + 310000);
        CHECK(r.ok() && r.value(2).time_ms > 243000 + 300000);
    }
    {   // a lost answer in a fault scan: that unit is asked once more
        FakeCar car = carNamed("f15-50i");
        car.units[0x12].lose = 1;
        Reader r(p);
        Drive d(r, car);
        r.want(0, 1);
        d.runUntil(8000);
        CHECK(r.ok() && r.scanDone() == 1 && r.faults(0).complete() && r.faults(0).dtcs.size() == 2);
        CHECK(r.faults(1).complete() && count(d, wrap(0x12, B("19 02 0C"))) == 2);
        car.units[0x12].silent = true;                  // and no more than twice, though it has answered before
        r.want(0, 2);
        d.runUntil(20000);
        CHECK(r.ok() && r.scanDone() == 2 && r.faults(0).state == FaultResult::kSilent && r.faults(1).complete());
        CHECK(count(d, wrap(0x12, B("19 02 0C"))) == 4 && !r.silent(0x12));
    }
    {   // the late answer of a dynamic read never becomes another value's
        Profile q = profileOf("value a 12 dyn 4841 0 2 u 1 0 0 70000 1000\nvalue b 12 dyn 4CF0 0 2 u 1 0 0 70000 1000");
        Reader r(q);
        r.markAnswered(0x12);
        r.want(3, 0);
        const Bytes cleared = FakeCar::reply(0x12, B("6C 03 F3 03")), defined = FakeCar::reply(0x12, B("6C 01 F3 03"));
        CHECK(!r.next(1000).empty()); r.sent(true, 1000);
        r.receive(&cleared[0], cleared.size(), 1010);
        CHECK(!r.next(1011).empty()); r.sent(true, 1011);
        r.receive(&defined[0], defined.size(), 1020);
        CHECK(r.next(1021) == wrap(0x12, B("22 F3 03"))); r.sent(true, 1021);
        r.tick(3022);
        for (long long t = 3022; t < 3022 + kQuietMs; t += 100) CHECK(r.next(t).empty());   // no request to meet it
        const Bytes late = FakeCar::reply(0x12, B("62 F3 03 11 22"));
        r.receive(&late[0], late.size(), 5900);
        CHECK(r.ok() && r.ignored() == 1 && !r.value(0).time_ms && !r.value(1).time_ms);
        CHECK(r.next(6100) == wrap(0x12, B("2C 03 F3 03"))); r.sent(true, 6100);   // from the start again
        r.receive(&late[0], late.size(), 6110);         // later still, while a new read is out: dropped too
        CHECK(r.ok() && r.waiting() && r.ignored() == 2);
        r.receive(&cleared[0], cleared.size(), 6120);
        CHECK(r.ok() && !r.next(6121).empty());
    }
    {   // a late answer from one unit while another is asked does not end the session
        Reader r(p);
        r.markAnswered(0x18);
        r.want(1, 0);
        CHECK(!r.next(1).empty()); r.sent(true, 1);
        r.tick(2002);
        r.want(4, 0);
        CHECK(r.next(2300)[6] == 0x12); r.sent(true, 2300);
        const Bytes late = FakeCar::reply(0x18, B("62 DA 2E 00 03"));
        r.receive(&late[0], late.size(), 2310);
        CHECK(r.ok() && r.waiting() && r.ignored() == 1);
    }
    {   // PIDs the engine keeps quiet about do not stop the values it answers
        Profile q = profileOf("value a 12 direct 580F 0 1 u 1 0 0 255 1000\nvalue x 12 obd 7A 0 1 u 1 0 0 255 1000\n"
                              "value y 12 obd 7C 0 1 u 1 0 0 255 1000\nvalue z 12 obd 8B 0 1 u 1 0 0 255 1000");
        FakeCar car = carNamed("f15-50i");
        car.units[0x12].mute_pid[0x7A] = car.units[0x12].mute_pid[0x7C] = car.units[0x12].mute_pid[0x8B] = true;
        Reader r(q);
        Drive d(r, car);
        r.want(15, 0);
        long long gap = 0;
        while (d.now_ms < 120000 && r.ok()) {
            d.step();
            if (r.value(0).time_ms && d.now_ms - r.value(0).time_ms > gap) gap = d.now_ms - r.value(0).time_ms;
        }
        CHECK(r.ok() && !r.silent(0x12) && r.value(1).misses >= 2);
        CHECK(gap < 10000);                             // the page blanks a value after 10 s
    }
    {   // the head unit is busy once (NRC 21): asked again, for values and for a scan
        FakeCar car = carNamed("f15-50i");
        car.units[0x12].hu_nrc = 0x21;
        Reader r(p);
        Drive d(r, car);
        r.want(0, 1);
        d.runUntil(1000);
        CHECK(r.ok() && r.lost() == 1 && !r.silent(0x12));
        car.units[0x12].hu_nrc = 0;
        d.runUntil(6000);
        CHECK(r.ok() && r.scanDone() == 1 && r.faults(0).complete());
    }
    {   // the head unit passes values on but not a fault request: the values go on, the list is "not reachable"
        FakeCar car = carNamed("f15-50i");
        Reader r(p);
        Drive d(r, car);
        r.want(7, 0);
        d.runUntil(2000);
        car.units[0x12].hu_nrc = 0x31;
        r.want(0, 1);
        d.runUntil(4000);
        car.units[0x12].hu_nrc = 0;
        r.want(7, 1);
        d.runUntil(8000);
        CHECK(r.ok() && r.faults(0).state == FaultResult::kUnreachable && r.faults(0).nrc == 0x31);
        CHECK(!r.silent(0x12) && r.value(2).time_ms > 6500);
    }
}

static void testFailures() {
    Profile p = profileOf(kN55);
    {   // the head unit refuses every request: each unit is out of reach, the session has nothing left to do
        FakeCar car = carNamed("f15-50i");
        car.hu_refuses = true;
        Reader r(p);
        Drive d(r, car);
        r.want(3, 1);
        d.runUntil(4000);
        CHECK(r.ok() && r.silent(0x12) && r.silent(0x18) && r.allSilent() && r.huRefusals() == 2);
        CHECK(r.faults(0).state == FaultResult::kUnreachable && r.faults(0).nrc == 0x22 && r.scanDone() == 1);
        CHECK(formatFaults(r, p).find("U 12 unreachable 22 0 0\n") != std::string::npos);
    }
    {   // the head unit will not pass requests to the gearbox on (myNBT 1.3.0 "routine-refused"): only that unit
        FakeCar car = carNamed("f15-50i");
        car.units[0x18].hu_nrc = 0x31;
        Reader r(p);
        Drive d(r, car);
        r.want(7, 1);
        d.runUntil(6000);
        CHECK(r.ok() && r.silent(0x18) && !r.silent(0x12) && !r.allSilent() && r.huRefusedUnit() == 0x18);
        CHECK(r.faults(1).state == FaultResult::kUnreachable && r.faults(1).nrc == 0x31);
        CHECK(r.faults(0).state == FaultResult::kRead && r.faults(0).complete());
        CHECK(r.value(2).time_ms > 3000 && r.value(0).time_ms == 0);   // the engine goes on
    }
    {   // a head unit refusal while nothing is asked still ends the session: it cannot belong to anything
        Reader r(p);
        const Bytes f = B("F0 63 7F 31 22");
        r.receive(&f[0], f.size(), 10);
        CHECK(!r.ok() && !strcmp(r.error(), "hu-refusal"));
    }
    {   // a fault list that does not cover the asked statuses proves nothing, nor does a cut one
        FakeCar car = carNamed("f15-50i");
        car.units[0x12].avail = 0x01;
        Reader r(p);
        Drive d(r, car);
        r.want(0, 1);
        d.runUntil(3000);
        CHECK(r.ok() && r.faults(0).state == FaultResult::kRead && r.faults(0).unsure && !r.faults(0).complete());
        CHECK(formatFaults(r, p).find("U 12 read 00 4 ") != std::string::npos);
    }
    {   // a refused identifier is put aside, the reader goes on
        FakeCar car = carNamed("f15-50i");
        car.units[0x18].refuse[0xDA12] = 0x31;
        Reader r(p);
        Drive d(r, car);
        r.want(3, 0);
        d.runUntil(6000);
        CHECK(r.ok() && r.value(1).time_ms == 0 && r.value(0).time_ms > 0);
        CHECK(count(d, wrap(0x18, B("22 DA 12"))) == 2);   // at about 0 s and 5 s
    }
    {   // an answer nobody asked for
        Reader r(p);
        const Bytes f = B("F0 63 71 01 0F 0B 18 00 05 62 DA 2E 00 03");
        r.receive(&f[0], f.size(), 10);
        CHECK(!r.ok() && !strcmp(r.error(), "unexpected-reply"));
    }
    {   // an answer from the wrong unit while one is outstanding
        FakeCar car = carNamed("f15-50i");
        Reader r(p);
        r.want(1, 0);
        const Bytes f = r.next(1);
        r.sent(true, 1);
        CHECK(f[6] == 0x18);
        const Bytes wrong = FakeCar::reply(0x12, B("62 58 0F 64"));
        r.receive(&wrong[0], wrong.size(), 50);
        CHECK(!r.ok() && !strcmp(r.error(), "bad-frame"));
    }
    {   // a DSI send that never returns ends everything, after the reader loop's own 5 s
        Reader r(p);
        r.want(1, 0);
        CHECK(!r.next(1).empty());
        r.tick(2500);
        CHECK(r.ok() && r.waiting());                     // a slow send alone is not the end
        r.tick(5001);
        CHECK(!r.ok() && !strcmp(r.error(), "blocked-send"));
    }
    {   // a late copy of a dynamic read's first answer lands while the second step is out: dropped, not an error
        Profile q;
        CHECK(q.parseLine("value boost 12 dyn 4841 0 2 u 1 0 0 70000 1000"));
        Reader r(q);
        r.want(1, 0);
        CHECK(!r.next(1000).empty());
        r.sent(true, 1000);
        const Bytes cleared = FakeCar::reply(0x12, B("6C 03 F3 03"));
        r.receive(&cleared[0], cleared.size(), 1040);
        CHECK(!r.next(1041).empty());
        r.sent(true, 1041);
        r.receive(&cleared[0], cleared.size(), 1042);
        CHECK(r.ok() && r.ignored() == 1 && r.waiting());
        const Bytes defined = FakeCar::reply(0x12, B("6C 01 F3 03"));
        r.receive(&defined[0], defined.size(), 1080);
        CHECK(!r.next(1081).empty());
        r.sent(true, 1081);
        const Bytes longer = FakeCar::reply(0x12, B("62 F3 03 11 22 33 44"));   // a list that held more than ours
        r.receive(&longer[0], longer.size(), 1120);
        CHECK(r.ok() && !r.value(0).time_ms && r.value(0).failures == 1);   // put aside, never shown
    }
    {   // the same request asked again may get the same bytes: that is its answer, not a copy
        Profile q;
        CHECK(q.parseLine("value a 12 direct 4000 0 1 u 1 0 0 255 250"));
        Reader r(q);
        r.want(1, 0);
        const Bytes a = FakeCar::reply(0x12, B("62 40 00 05"));
        CHECK(!r.next(1000).empty());
        r.sent(true, 1000);
        r.receive(&a[0], a.size(), 1040);
        CHECK(!r.next(1300).empty());
        r.sent(true, 1300);
        r.receive(&a[0], a.size(), 1340);
        CHECK(r.ok() && !r.waiting() && r.value(0).time_ms == 1340 && r.ignored() == 0);
    }
    {   // the same refusal for two identifiers in a row is two answers: 7F 22 31 names no identifier
        Profile q;
        CHECK(q.parseLine("value a 12 direct 4000 0 1 u 1 0 0 255 250"));
        CHECK(q.parseLine("value b 12 direct 4001 0 1 u 1 0 0 255 250"));
        Reader r(q);
        r.want(3, 0);
        const Bytes no = FakeCar::reply(0x12, B("7F 22 31"));
        CHECK(!r.next(1000).empty());
        r.sent(true, 1000);
        r.receive(&no[0], no.size(), 1040);
        CHECK(!r.next(1300).empty());
        r.sent(true, 1300);
        r.receive(&no[0], no.size(), 1340);
        CHECK(r.ok() && !r.waiting() && r.ignored() == 0 && r.value(0).failures == 1 && r.value(1).failures == 1);
    }
    {   // a head-unit refusal just after a timeout belongs to the request that timed out
        Profile q;
        CHECK(q.parseLine("value a 12 direct 4000 0 1 u 1 0 0 255 250"));
        Reader r(q);
        r.want(1, 0);
        CHECK(!r.next(1000).empty());
        r.sent(true, 1000);
        r.tick(3001);
        const uint8_t refusal[] = {0xF0, 0x63, 0x7F, 0x31, 0x22};
        r.receive(refusal, sizeof refusal, 3100);
        CHECK(r.ok() && r.ignored() == 1);
        r.receive(refusal, sizeof refusal, 9000);          // much later, with nothing asked: still the end
        CHECK(!r.ok() && !strcmp(r.error(), "hu-refusal"));
    }
    {   // nothing is sent before the page asks
        FakeCar car = carNamed("f15-50i");
        Reader r(p);
        Drive d(r, car);
        d.runUntil(3000);
        CHECK(d.sent.empty());
    }
}

static Identity runIdentity(const char* name, Catalog& catalog, Identity& gearbox) {
    FakeCar car = carNamed(name);
    const Profile who = identityProfile();
    Reader r(who);
    r.want(3, 0);
    Drive d(r, car);
    Identity engine;
    while (d.now_ms < 8000 && r.ok()) {
        d.step();
        engine = identify(r, 0, kEngine, catalog);
        gearbox = identify(r, 1, kGearbox, catalog);
        if (settled(engine) && settled(gearbox) && !r.waiting()) break;
    }
    CHECK(r.ok() && car.forbidden == 0);
    // once; an engine that refused is asked again while a missing gearbox gets its second try
    CHECK(count(d, wrap(0x12, B("22 F1 50"))) == (engine.state == Identity::kNoIndex ? 2u : 1u));
    return engine;
}

static void testDetect() {
    Catalog c;
    CHECK(c.load("profiles/index.cfg"));
    Identity g;
    Identity e = runIdentity("f15-30d", c, g);
    CHECK(e.state == Identity::kKnown && e.index == 0x0F1EF0 && e.entry && e.entry->sgbd == "D73N57E0");
    CHECK(choose("auto", e, "engine-generic.cfg") == "engine-dde7-n57.cfg");
    CHECK(choose("auto", g, "gearbox-generic.cfg") == "gearbox-zf8hp.cfg");
    CHECK(choose("engine-dde7-n47.cfg", e, "engine-generic.cfg") == "engine-dde7-n47.cfg");   // car.cfg wins
    e = runIdentity("f30-328i", c, g);
    CHECK(e.entry && e.entry->profile == "engine-mevd1724.cfg" && g.state == Identity::kSilent);
    CHECK(choose("auto", g, "gearbox-generic.cfg") == "gearbox-generic.cfg");
    e = runIdentity("unknown", c, g);
    CHECK(e.state == Identity::kNoIndex && !e.entry && choose("auto", e, "engine-generic.cfg") == "engine-generic.cfg");
    FakeCar odd = carNamed("f15-30d");
    odd.units[0x12].index = 0x0FFFFF;   // a unit not in the table
    Reader r(identityProfile());   // the Reader keeps its own copy of the profile
    r.want(3, 0);
    Drive d(r, odd);
    d.runUntil(1500);
    const Identity x = identify(r, 0, kEngine, c);
    CHECK(x.state == Identity::kKnown && !x.entry && choose("auto", x, "engine-generic.cfg") == "engine-generic.cfg");
    CHECK(formatIdentity(kEngine, x, "engine-generic.cfg") == "I1 12 known 0FFFFF - engine-generic.cfg\n");
}


// what the other projects saw on cars, each as a test (docs/FINDINGS.md)
static void testHardening() {
    Profile p = profileOf(kN55);
    {   // the head unit says "pending" (F0 63 7F 31 78): wait, do not end the session
        Reader r(p);
        r.want(1, 0);
        const Bytes f = r.next(1);
        r.sent(true, 1);
        const Bytes pend = B("F0 63 7F 31 78");
        r.receive(&pend[0], pend.size(), 1500);
        r.tick(3000);                                   // past 2 s, inside 5 s
        CHECK(r.ok() && r.waiting());
        const Bytes ans = FakeCar::reply(0x18, B("62 DA 2E 00 03"));
        r.receive(&ans[0], ans.size(), 3100);
        CHECK(r.ok() && r.value(0).tenths == 30);
        CHECK(f == wrap(0x18, B("22 DA 2E")));
    }
    {   // pending does not extend forever: 5 s from the send at most
        Reader r(p);
        r.want(1, 0);
        r.next(1);
        r.sent(true, 1);
        const Bytes pend = FakeCar::reply(0x18, B("7F 22 78"));
        r.receive(&pend[0], pend.size(), 1000);
        r.receive(&pend[0], pend.size(), 4000);
        r.tick(5002);
        CHECK(r.ok() && !r.waiting() && r.lost() == 1); // a miss, not a crash
        CHECK(!r.silent(0x18));                         // it said "busy", so it is there
    }
    {   // the same answer twice (one copy per receiver): the second is ignored
        Reader r(p);
        r.want(1, 0);
        r.next(1);
        r.sent(true, 1);
        const Bytes ans = FakeCar::reply(0x18, B("62 DA 2E 00 03"));
        r.receive(&ans[0], ans.size(), 60);
        r.receive(&ans[0], ans.size(), 61);
        CHECK(r.ok() && r.value(0).tenths == 30);
    }
    {   // an empty F303 slot refuses 2C 03: the define and the read still follow
        Profile d = profileOf("value soot 12 dyn 44BE 0 2 u 0.015259 0 0 200 2000 guess");
        CHECK(d.values[0].trust == kTrustGuess);
        Reader r(d);
        r.want(1, 0);
        CHECK(r.next(1) == wrap(0x12, B("2C 03 F3 03")));
        r.sent(true, 1);
        const Bytes no = FakeCar::reply(0x12, B("7F 2C 31"));
        r.receive(&no[0], no.size(), 50);
        CHECK(r.next(51).empty());                      // the usual gap first
        CHECK(r.next(50 + kGapMs) == wrap(0x12, B("2C 01 F3 03 44 BE 01 02")));
    }
    {   // a fault list cut inside a record keeps its whole records and says it was cut
        std::vector<Dtc> d;
        bool more, cut;
        CHECK(parseDtcs(B("59 02 FF 12 03 08 09 4F 5A"), d, more, cut) && cut && d.size() == 1);
        CHECK(!parseDtcs(B("59 02 FF 12 03 08 09 4F 5A"), d, more));   // the strict form refuses it
        FakeCar car = carNamed("f15-50i");
        car.units[0x12].cut = 2;                       // the engine's answer loses its last two bytes
        Reader r(p);
        Drive dr(r, car);
        r.want(0, 1);
        dr.runUntil(3000);
        CHECK(r.ok() && r.faults(0).state == FaultResult::kRead && r.faults(0).cut && r.faults(0).dtcs.size() == 1);
        CHECK(formatFaults(r, p).find("U 12 read 00 2 1\n") != std::string::npos);
    }
    {   // a refused trust word and a 15th field are not accepted
        Profile q;
        CHECK(!q.parseLine("value x 12 direct 4205 0 2 u 1 0 0 9 1000 maybe"));
        CHECK(!q.parseLine("value x 12 direct 4205 0 2 u 1 0 0 9 1000 car extra"));
        CHECK(q.parseLine("value x 12 direct 4205 0 2 u 1 0 0 9 1000 car"));
    }
    {   // every value file carries a trust word, and the N57's DPF values come from its own tables
        Profile n57;
        CHECK(n57.load("profiles/engine-dde7-n57.cfg"));
        CHECK(n57.find("soot") >= 0 && n57.values[n57.find("soot")].trust == kTrustTable);
        CHECK(n57.find("oil_dde") >= 0 && n57.find("regen_mode") >= 0);
        const char* diesels[] = {"n57", "n47", "bx7"};   // each fits the reader together with its gearbox
        for (unsigned i = 0; i < 3; ++i) {
            Profile d;
            CHECK(d.load((std::string("profiles/engine-dde7-") + diesels[i] + ".cfg").c_str()) &&
                  d.append("profiles/gearbox-zf8hp.cfg"));
        }
        // only the mode word's last byte is read, so any word is in range
        ValueDef mode = n57.values[n57.find("regen_mode")];
        int tenths = 0;
        unsigned raw = 0;
        const uint8_t word[] = {0x80, 0x14, 0x00, 0x02};
        CHECK(mode.first == 3 && mode.bytes == 1);
        CHECK(mode.decode(word, 4, tenths, raw) && tenths == 2 && raw == 2u);
        CHECK(n57.find("regen_obd") >= 0 && n57.values[n57.find("regen_obd")].obd);
        Profile zf;
        CHECK(zf.load("profiles/gearbox-zf8hp.cfg") && zf.find("gear") < 0);   // the gear is not read any more
    }
}

static void testReviewFixes() {
    const char* direct = "value a 12 direct 4000 0 1 u 1 0 0 255 250";
    {   // the answer comes after 2 s while the DSI send has not returned: it is taken
        Reader r(profileOf(direct));
        r.want(1, 0);
        CHECK(!r.next(1000).empty());
        const Bytes ans = FakeCar::reply(0x12, B("62 40 00 05"));
        r.receive(&ans[0], ans.size(), 3100);
        CHECK(r.ok() && !r.waiting() && r.lost() == 0 && r.value(0).tenths == 50);
        CHECK(!r.next(3400).empty());                  // a send that never returns still ends the session
        r.tick(8400);
        CHECK(!r.ok() && !strcmp(r.error(), "blocked-send"));
    }
    {   // the same head-unit refusal twice (one copy per receiver)
        Reader r(profileOf(direct));
        r.want(1, 0);
        r.next(1000);
        r.sent(true, 1000);
        const Bytes busy = B("F0 63 7F 31 21");
        r.receive(&busy[0], busy.size(), 1050);
        r.receive(&busy[0], busy.size(), 1060);
        CHECK(r.ok() && r.ignored() == 1 && r.huRefusals() == 1);
    }
    {   // a second copy of the refused clear of F303 does not pass for the define's answer
        Reader r(profileOf("value a 12 dyn 4000 0 1 u 1 0 0 255 250"));
        r.want(1, 0);
        r.next(1000);
        r.sent(true, 1000);
        const Bytes no = FakeCar::reply(0x12, B("7F 2C 31"));
        r.receive(&no[0], no.size(), 1060);
        CHECK(r.next(1060).empty());
        r.receive(&no[0], no.size(), 1100);
        CHECK(r.ok() && r.ignored() == 1);
        CHECK(r.next(1310) == wrap(0x12, B("2C 01 F3 03 40 00 01 01")));
        r.sent(true, 1310);
        const Bytes defined = FakeCar::reply(0x12, B("6C 01 F3 03"));
        r.receive(&defined[0], defined.size(), 1370);
        CHECK(r.ok() && r.next(1370) == wrap(0x12, B("22 F3 03")));
    }
    {   // a V8's second bank is only asked by the fault scan: before that it says nothing
        Profile v8;
        CHECK(v8.load("profiles/engine-v8-twin.cfg") && v8.append("profiles/gearbox-zf8hp.cfg"));
        Reader r(v8);
        r.markSilent(0x12);
        r.markSilent(0x18);
        CHECK(r.allSilent());
        r.markAnswered(0x13);
        CHECK(!r.allSilent());
    }
    {   // J1979's support byte: without bit 0 the bytes after it say nothing
        Profile n47;
        CHECK(n47.load("profiles/engine-dde7-n47.cfg"));
        const ValueDef regen = n47.values[n47.find("regen_obd")];
        int tenths = 0;
        unsigned raw = 0;
        const uint8_t unsupported[] = {0x00, 0x01}, supported[] = {0x01, 0x01};
        CHECK(!regen.decode(unsupported, 2, tenths, raw));
        CHECK(regen.decode(supported, 2, tenths, raw) && tenths == 10);
    }
    {   // ranges a tenths int cannot hold, and trailing words
        Profile p;
        CHECK(!p.parseLine("value a 12 direct 4000 0 1 u 1 0 nan 255 250"));
        CHECK(!p.parseLine("value a 12 direct 4000 0 1 u 1 0 0 1e12 250"));
        CHECK(!p.parseLine("faults 12 0C engine extra"));
        CHECK(p.value_count == 0 && p.fault_count == 0);
    }
    // a description cut between two words does not glue the next one on
    CHECK(cleanText((std::string(95, 'x') + " yz").c_str()) == std::string(95, 'x'));
    CHECK(cleanText((std::string(94, 'x') + " yz").c_str()) == std::string(94, 'x') + " y");
}

static void testRoute() {
    unsigned a = 0;
    // count 2: {0x1004, 06F0}, {0x2007, 0x5200}
    const Bytes reg = B("02 00 00 00 04 10 F0 06 07 20 00 52");
    CHECK(tunnelAddress(&reg[0], reg.size(), a) == kRegistryFound && a == 0x1004);
    const Bytes none = B("01 00 00 00 07 20 00 52");
    CHECK(tunnelAddress(&none[0], none.size(), a) == kRegistryNoTunnel && !a);
    const Bytes two = B("02 00 00 00 04 10 F0 06 05 10 F0 06");
    CHECK(tunnelAddress(&two[0], two.size(), a) == kRegistryAmbiguous && !a);
    const Bytes ffff = B("01 00 00 00 FF FF F0 06");
    CHECK(tunnelAddress(&ffff[0], ffff.size(), a) == kRegistryAmbiguous);
    const Bytes bad = B("03 00 00 00 04 10 F0 06");
    CHECK(tunnelAddress(&bad[0], bad.size(), a) == kRegistryBad);
    Envelope m = {0x1004, 0x2063, 6, 0xF0, 0x050, 0xC};
    CHECK(ours(m, 0x1004, 0x2063));
    m.dst = 0x2065;                                   // a reply for another client of the tunnel
    CHECK(!ours(m, 0x1004, 0x2063));
    m.dst = 0x2063; m.op = 0xF;                       // an error, not a result
    CHECK(!ours(m, 0x1004, 0x2063));
    m.op = 0xC;
    CHECK(!ours(m, 0, 0x2063));
}

static std::string tempDir() {
    char t[] = "/tmp/nbtdash-test-XXXXXX";
    const char* d = mkdtemp(t);
    return d ? d : "";
}

static bool touch(const std::string& path) {
    FILE* f = fopen(path.c_str(), "w");
    return f && fclose(f) == 0;
}

static bool there(const std::string& path) { return access(path.c_str(), F_OK) == 0; }

// the startup guard the page really uses (platform/idrive/startup_guard.hpp): one start that never ran two minutes
// switches the app off, a restart in the same boot too, a proven install is only watched within one boot, and any of
// the six kill files stops it
static void testGuard() {
    const std::string dir = tempDir(), ram = tempDir(), stick = tempDir();
    CHECK(!dir.empty() && !ram.empty() && !stick.empty());
    const std::string armed = dir + "/armed", attempt = dir + "/attempt", attempt_tmp = dir + "/attempt.tmp",
                      disabled = dir + "/disabled", disabled_tmp = dir + "/disabled.tmp", loaded = ram + "/loaded";
    std::string kill[6];
    static const char* const names[] = {"disable_nbtdash.txt", "disable_aacp.txt", "disable_bimmerconnectlite.txt"};
    for (unsigned i = 0; i < 6; ++i) kill[i] = stick + "/usb" + char('0' + i % 2) + "-" + names[i / 2];
    const page_guard::Paths paths = {dir.c_str(), armed.c_str(), attempt.c_str(), attempt_tmp.c_str(), disabled.c_str(),
                                     disabled_tmp.c_str(), loaded.c_str(), kill[0].c_str(), kill[1].c_str(),
                                     kill[2].c_str(), kill[3].c_str(), kill[4].c_str(), kill[5].c_str()};
    const char* why = 0;
    CHECK(!page_guard::allow(paths, why) && !strcmp(why, "skip: not armed"));   // nothing before the installer arms it
    CHECK(touch(armed));
    CHECK(page_guard::allow(paths, why) && there(attempt) && there(loaded));      // the start is counted
    CHECK(!page_guard::allow(paths, why) && there(disabled));                    // a second load in the same boot
    unlink(disabled.c_str());
    unlink(loaded.c_str());
    CHECK(!page_guard::allow(paths, why) && there(disabled));                    // the next boot finds the attempt
    unlink(disabled.c_str());
    unlink(attempt.c_str());
    CHECK(page_guard::allow(paths, why));
    CHECK(page_guard::prove(paths) && !there(attempt));                          // ran two minutes
    unlink(loaded.c_str());
    for (int i = 0; i < 5; ++i) {                                                // proven: short boots are fine
        CHECK(page_guard::allow_proven(paths, why));
        unlink(loaded.c_str());
    }
    for (unsigned i = 0; i < 6; ++i) {                                           // every kill file wins
        CHECK(touch(kill[i]));
        CHECK(!page_guard::allow_proven(paths, why) && !strcmp(why, "skip: USB disable"));
        unlink(kill[i].c_str());
    }
}

static void testLogAndLock() {
    const std::string dir = tempDir();
    LogFile log(dir + "/r.log", 1000);
    for (int i = 0; i < 500; ++i) CHECK(log.line("a line of about forty characters ......"));
    struct stat st;
    CHECK(stat((dir + "/r.log").c_str(), &st) == 0 && st.st_size <= 1000);
    CHECK(stat((dir + "/r.log.old").c_str(), &st) == 0 && st.st_size <= 1000);
    std::string longLine(5000, 'x');
    CHECK(log.line(longLine.c_str()));                // cut, not refused
    CHECK(stat((dir + "/r.log").c_str(), &st) == 0 && st.st_size <= 1000);

    const std::string lockPath = dir + "/reader.lock";
    ReaderLock mine;
    CHECK(mine.take(lockPath.c_str()));
    CHECK(!lockHeldBy(getpid(), lockPath.c_str()));   // and asking about ourselves does not drop it (the child below)
    const pid_t child = fork();
    if (child == 0) {                                 // another process cannot take it while we hold it
        ReaderLock other;
        _exit(other.take(lockPath.c_str()) ? 1 : 0);
    }
    int status = 0;
    waitpid(child, &status, 0);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    const pid_t holder = fork();
    if (holder == 0) {                                // a process that dies holding it leaves it free
        mine.release();
        ReaderLock l;
        if (!l.take(lockPath.c_str())) _exit(3);
        _exit(0);                                     // dies without releasing
    }
    mine.release();
    waitpid(holder, &status, 0);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    ReaderLock again;
    CHECK(again.take(lockPath.c_str()));
}

static void testDemand() {
    Policy pol(1000);
    Want w;
    CHECK(pol.check(0, 1500, false, w) == Policy::kPause);            // no page asked yet
    CHECK(pol.check("W1 2000 3 0\n", 2100, false, w) == Policy::kSend && w.mask == 3);
    CHECK(pol.check("W1 2000 3 0\n", 2600, false, w) == Policy::kPause);   // 600 ms old: the page went away
    CHECK(pol.check("W1 2700 3 0\n", 2750, true, w) == Policy::kPause);    // iDrive is down
    CHECK(pol.check("W1 2700 3 0\n", 12101, false, w) == Policy::kExit);   // 10 s without a fresh request
    CHECK(pol.check("W1 99999 3 0\n", 3000, false, w) == Policy::kBad);    // from the future
    CHECK(pol.check("junk", 3000, false, w) == Policy::kBad);
}

static void testDtcTexts() {
    char path[] = "/tmp/nbtdash-texts-XXXXXX";
    const int fd = mkstemp(path);
    CHECK(fd >= 0);
    const std::string table =
        "# a comment\n"
        "A 12|Engine\n"
        "C 12,13 140101|Misfire  cylinder 1\r\n"
        "C 12 140101|a later line for the same code\n"
        "C 18 4F5A61|Gearbox\toil temperature | too high\n"
        "C 12 12345|five digits: ignored\n"
        "C 12 ZZZZZZ|not hex: ignored\n"
        "C 12 ABCDEF\n"
        "C 12 0D1E2F|" + std::string(200, 'x') + "\n";
    CHECK(write(fd, table.data(), table.size()) == ssize_t(table.size()) && !close(fd));
    DtcTexts t;
    t[dtcKey(0x12, 0x140101)] = "old";
    t[dtcKey(0x13, 0x140101)];
    t[dtcKey(0x18, 0x4F5A61)];
    t[dtcKey(0x12, 0xABCDEF)];
    t[dtcKey(0x12, 0x0D1E2F)];
    t[dtcKey(0x12, 0x999999)] = "stale";
    CHECK(lookupTexts(path, t));
    CHECK(t[dtcKey(0x12, 0x140101)] == "Misfire cylinder 1");    // first line wins, spaces folded, CR dropped
    CHECK(t[dtcKey(0x13, 0x140101)] == "Misfire cylinder 1");    // a line for two units
    CHECK(t[dtcKey(0x18, 0x4F5A61)] == "Gearbox oil temperature too high");  // a tab or a bar becomes a space
    CHECK(t[dtcKey(0x12, 0xABCDEF)].empty() && t[dtcKey(0x12, 0x999999)].empty());
    CHECK(t[dtcKey(0x12, 0x0D1E2F)] == std::string(kDtcTextMax, 'x'));
    CHECK(t.size() == 6);                                         // only the codes asked for
    unlink(path);
    CHECK(!lookupTexts(path, t));
    // the page's buffer holds the largest record: every unit with 64 codes, each with the longest text
    CHECK(40 + kMaxFaultUnits * (40 + 64 * (13 + kDtcTextMax + 1)) < 32768);
}

static void testRecords() {
    Want w;
    CHECK(parseWant("W1 12345 7 2\n", w) && w.ms == 12345 && w.mask == 7 && w.scan == 2);
    CHECK(!parseWant("W1 12345 7\n", w));
    CHECK(!parseWant("W1 0 7 2\n", w));
    CHECK(!parseWant("W1 1 7 2", w));
    Profile p = profileOf(kN55);
    Reader r(p);
    CHECK(formatValues(r, p.value_count) == "V1 0 -1 0 -1 0 -1 0\n");
}

int main() {
    testTunnel();
    testDtcs();
    testProfiles();
    testValues();
    testDynamicAndObd();
    testScan();
    testLostAnswers();
    testSilentUnits();
    testFailures();
    testDetect();
    testRecords();
    testDtcTexts();
    testHardening();
    testReviewFixes();
    testRoute();
    testGuard();
    testLogAndLock();
    testDemand();
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
