// SPDX-License-Identifier: GPL-3.0-only
// nbt-hud's logic, with no head-unit calls, so all of it runs in the PC tests (tests/test_hud.cpp).
//
// What it does (apps/nbt-hud/README.md):
//   - listens to the car's Vehicle block on MOST (FBlock 05, instance 00, op Status). EngineSpeed2, function 0x0CD0, is
//     two bytes, big endian, a quarter of an rpm each: the Supra NBT Evo HUD project reads it so (bryanmishkin/
//     supra-native-hud, COMPATIBILITY.md). Whether an F15 sends it is what the first run in the car is for, so every
//     function of the block is counted and its first bytes are logged once.
//   - with --draw only: writes the rpm into the cluster's HUD terminal (FBlock 0x82, instance 00), into the fields BMW's
//     navigation uses on a 6WA with the colour HUD (F15, F11; simex31/nbt-aacp nbt_cluster.cpp kF15Hud): the number in
//     the distance field, "rpm" in its unit field, the gauge as BMW's distance bar (0..255).
//   - steps aside whenever someone else guides: the phone's navigation (nav.state of nbt-aacp or BimmerConnect
//     Lite, and 5 s after it), the iDrive navigation or nbt_cluster drawing (results of drawing commands that are not
//     ours), iDrive down, or the cluster refusing our commands. Fields someone else took over are not hidden: they are
//     the same ones, and nbt_cluster makes them visible only once per route.
//   - which cluster this is, and so which fields: cluster.hpp asks it first. The comments below name the 6WA-full's.
// Every message format comes from nbt_cluster.cpp, where it was tried in cars. Nothing here sends a Set (the bar's
// op 0 is a Start: 0x227 is a method, not a property).
#ifndef NBT_HUD_HUD_HPP
#define NBT_HUD_HUD_HPP

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
#include "apps/nbt-hud/area_test.hpp"
#include "apps/nbt-hud/bar_rpm.hpp"
#include "apps/nbt-hud/codes.hpp"
#include "apps/nbt-hud/dial.hpp"
#include "apps/nbt-hud/draw_guard.hpp"
#include "apps/nbt-hud/cluster.hpp"
#include "apps/nbt-hud/gear.hpp"
#include "apps/nbt-hud/messages.hpp"
#include "apps/nbt-hud/picture.hpp"
#include "apps/nbt-hud/sport.hpp"

namespace hud {

// what the app needs to know about the head unit, read every step (files in the car, plain flags in the tests)
struct World {
    bool linkUp;          // the MOST client is registered
    bool navActive;       // the phone guides: nav.state younger than 15 s with status 1 (or 3, rerouting)
    bool hmiDown;         // iDrive is restarting (BimmerConnect Lite's marker)
    int gear;             // iDrive's driving.gear (gear.hpp), 0 not known
    int driveMode;        // iDrive's driving.mode (sport.hpp), 0 not known
    bool leverOn;         // Display options: D, S or M with the gear
    char letter;          // what the gearbox says (lever.hpp), 0 not known
    bool stop;            // the stop file, a USB disable file, a signal or the time limit
    bool listening;       // messages are taken in; the installed service takes none while the HUD rpm is off
    bool settling;        // just switched on: listening first, whether somebody else draws, before anything is sent
    World() : linkUp(false), navActive(false), hmiDown(false), gear(0), driveMode(0), leverOn(false), letter(0), stop(false), listening(true), settling(false) {}
};

// EngineSpeed2: [hi][lo], quarter rpm; FFFF is "not known". Anything over 10000 rpm is taken for a misreading.
inline bool decodeRpm(const uint8_t* d, size_t n, int& rpm) {
    if (n != 2) return false;
    const unsigned raw = (unsigned(d[0]) << 8) | d[1];
    if (raw == 0xFFFFu || raw / 4 > 10000) return false;
    rpm = int(raw / 4);
    return true;
}

// ---- options -------------------------------------------------------------------------------------------------------

struct Options {
    bool draw;            // write to the HUD (without it nbt_hud only listens and logs)
    bool guidanceActive;  // also tell the cluster "route guidance active" while drawing, as BimmerConnect Lite's
                          // guidance-active option does for a 6WA that shows nothing without it
    bool getRpm;          // ask for EngineSpeed2 (a read-only Get) when 30 s pass without hearing it
    bool barAck;          // the bar with a confirmation, as before (Diagnostics): nbt_cluster hears these and waits 20 s
    char gear;            // Layout: 0 none, 'A' Text, 'B' Large, 'C' Dial, 'D' Sport
    int maxRpm;           // a full bar
    int minutes;          // the program ends by itself after this (1..240)
    Options() : draw(false), guidanceActive(false), getRpm(false), barAck(false), gear(0), maxRpm(kBarRpmDefault), minutes(30) {}
};

// false with the problem in why
inline bool parseOptions(int argc, char** argv, Options& o, std::string& why) {
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        if (!strcmp(a, "--draw")) o.draw = true;
        else if (!strcmp(a, "--guidance-active")) o.guidanceActive = true;
        else if (!strcmp(a, "--get-rpm")) o.getRpm = true;
        else if ((!strcmp(a, "--max-rpm") || !strcmp(a, "--minutes")) && i + 1 < argc) {
            char* end = 0;
            const long v = strtol(argv[++i], &end, 10);
            if (!end || *end) { why = std::string("not a number: ") + argv[i]; return false; }
            if (!strcmp(a, "--max-rpm")) {
                if (v < 1000 || v > 9000) { why = "--max-rpm must be 1000 to 9000"; return false; }
                o.maxRpm = int(v);
            } else {
                if (v < 1 || v > 240) { why = "--minutes must be 1 to 240"; return false; }
                o.minutes = int(v);
            }
        } else { why = std::string("unknown option: ") + a; return false; }
    }
    return true;
}

// the installed service's options file: the same options on one line, at most 200 characters ("--get-rpm
// --max-rpm 4500"). --draw is not taken from it (the draw file switches that), nor --minutes (a service has no limit)
inline bool parseOptionLine(const std::string& text, Options& o, std::string& why) {
    std::vector<std::string> words;
    std::string word;
    for (size_t i = 0; i <= text.size() && i <= 200; ++i) {
        const char c = i < text.size() ? text[i] : ' ';
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') { if (!word.empty()) words.push_back(word); word.clear(); }
        else word += c;
    }
    std::vector<char*> argv(1, (char*)"options");
    for (size_t i = 0; i < words.size(); ++i) {
        if (words[i] == "--draw" || words[i] == "--minutes") { why = "the options file may not hold " + words[i]; return false; }
        argv.push_back(&words[i][0]);
    }
    Options parsed = o;                        // a line with a mistake changes nothing
    if (!parseOptions(int(argv.size()), &argv[0], parsed, why)) return false;
    o = parsed;
    return true;
}

// ---- the phone's guidance -------------------------------------------------------------------------------------------

// The wall clock can be set back an hour (docs/FINDINGS.md), and nav.state's age says nothing then until its writer's
// next refresh, up to 5 s later: guidance seen just before is held that long
class NavSeen {
public:
    enum { kBackS = 5, kHoldMs = 6000 };
    NavSeen() : wall_(0), back_(-1), was_(false) {}
    // fresh: what nav.state says by the wall clock; wall in s, now monotonic in ms
    bool take(bool fresh, long long wall, long long now) {
        if (wall_ && wall < wall_ - kBackS) back_ = now;
        wall_ = wall;
        if (fresh && back_ != now) back_ = -1;   // the writer has refreshed: an end from now on is one
        if (!fresh && was_ && back_ >= 0 && now - back_ < kHoldMs) return true;
        was_ = fresh;
        return fresh;
    }
private:
    long long wall_, back_;
    bool was_;
};

// ---- the Vehicle block: EngineSpeed2 and what else is there ---------------------------------------------------------

// Every Status of 05/00 arrives once per receiver (nbt-aacp motion_feed.hpp): a kind is counted only for one receiver,
// so the rate is the car's, not the number of listeners. That is the one it was first heard for, until nothing came for
// it for half a second and another still gets it.
class VehicleFeed {
public:
    enum { kKinds = 64, kWindowMs = 10000, kRelockMs = 500 };

    VehicleFeed() : n_(0), others_(0), rpm_(-1), rpmMs_(-1), rpmCount_(0), rpmBad_(0), rpmSrc_(0), winStart_(-1),
                    winRpm_(0), winMin_(-1), winMax_(-1) {}

    // a Status of 05/00; the log gets one line the first time each function is heard
    void take(const In& m, long long now, Log& log) {
        if (m.fblock != kVehicle || m.inst != 0 || m.op != kOpStatus) return;
        Kind* k = find(m.fkt);
        if (!k) {
            if (n_ == kKinds) { ++others_; return; }
            k = &kinds_[n_++];
            k->fkt = m.fkt; k->src = m.src; k->dst = m.dst; k->count = 0; k->window = 0;
            char hex[3 * 8 + 1] = "";
            size_t o = 0;
            for (size_t i = 0; i < m.data.size() && i < 8; ++i) o += snprintf(hex + o, sizeof hex - o, "%02X ", m.data[i]);
            char line[160];
            snprintf(line, sizeof line, "05/00 %03X first heard: from %04X to %04X, %u bytes: %s%s", m.fkt, m.src, m.dst,
                     unsigned(m.data.size()), hex, m.fkt == kEngineSpeed2 ? "(EngineSpeed2)" : "");
            log.line(line);
        }
        else if (m.dst != k->dst) {
            if (now - k->ms < kRelockMs) return;   // the same message for another receiver
            k->dst = m.dst;                        // the one counted so far gets it no more
        }
        k->ms = now;
        ++k->count; ++k->window;
        if (m.fkt != kEngineSpeed2) return;
        int rpm = 0;
        if (!decodeRpm(m.data.empty() ? 0 : &m.data[0], m.data.size(), rpm)) { ++rpmBad_; return; }
        rpm_ = rpm; rpmMs_ = now; ++rpmCount_; ++winRpm_; rpmSrc_ = m.src;
        if (winMin_ < 0 || rpm < winMin_) winMin_ = rpm;
        if (rpm > winMax_) winMax_ = rpm;
    }

    // nothing is taken in for now: the next summary starts anew
    void pause() {
        for (int i = 0; i < n_; ++i) kinds_[i].window = 0;
        winStart_ = -1; winRpm_ = 0; winMin_ = winMax_ = -1;
    }

    // every 10 s one line: EngineSpeed2's rate and range, then the busiest other functions
    void summary(long long now, Log& log) {
        if (winStart_ < 0) { winStart_ = now; return; }
        if (now - winStart_ < kWindowMs) return;
        const double s = (now - winStart_) / 1000.0;
        char part[96];
        std::string line;
        if (winRpm_) snprintf(part, sizeof part, "05/00 in %.0f s: EngineSpeed2 %u (%.1f/s) rpm %d..%d last %d", s,
                              winRpm_, winRpm_ / s, winMin_, winMax_, rpm_);
        else snprintf(part, sizeof part, "05/00 in %.0f s: no EngineSpeed2", s);
        line = part;
        // the four busiest other kinds
        bool used[kKinds] = {false};
        unsigned total = 0;
        for (int i = 0; i < n_; ++i) if (kinds_[i].fkt != kEngineSpeed2) total += kinds_[i].window;
        for (int pick = 0; pick < 4; ++pick) {
            int best = -1;
            for (int i = 0; i < n_; ++i)
                if (!used[i] && kinds_[i].fkt != kEngineSpeed2 && kinds_[i].window &&
                    (best < 0 || kinds_[i].window > kinds_[best].window)) best = i;
            if (best < 0) break;
            used[best] = true;
            snprintf(part, sizeof part, "; %03X %.1f/s", kinds_[best].fkt, kinds_[best].window / s);
            line += part;
        }
        snprintf(part, sizeof part, "; %d kinds, %u other messages", n_, total);
        line += part;
        log.line(line.c_str());
        for (int i = 0; i < n_; ++i) kinds_[i].window = 0;
        winStart_ = now; winRpm_ = 0; winMin_ = winMax_ = -1;
    }

    int rpm() const { return rpm_; }
    long long rpmMs() const { return rpmMs_; }
    unsigned rpmCount() const { return rpmCount_; }
    unsigned rpmBad() const { return rpmBad_; }
    int kinds() const { return n_; }
    // who sends the block (for --get-rpm): the first kind's sender, 0 while nothing was heard
    uint16_t sender() const { return rpmSrc_ ? rpmSrc_ : (n_ ? kinds_[0].src : 0); }

private:
    struct Kind { uint16_t fkt, src, dst; unsigned count, window; long long ms; };
    Kind* find(uint16_t fkt) { for (int i = 0; i < n_; ++i) if (kinds_[i].fkt == fkt) return &kinds_[i]; return 0; }

    Kind kinds_[kKinds];
    int n_;
    unsigned others_;
    int rpm_;
    long long rpmMs_;
    unsigned rpmCount_, rpmBad_;
    uint16_t rpmSrc_;
    long long winStart_;
    unsigned winRpm_;
    int winMin_, winMax_;
};

// ---- the HUD terminal: our commands, their answers, and everybody else's -------------------------------------------

// Results of the cluster go to every client; ours are told apart by remembering what we sent (nbt_cluster.cpp onMsg).
// Foreign drawing results (polygons, buffer swaps, the cursor, the bar, circles, pictures), four or more within 3 s, mean that
// the iDrive navigation or nbt_cluster draws: we keep away for 20 s after the last such burst.
class Terminal {
public:
    enum { kPend = 128, kMatchMs = 8000, kSlowMatchMs = 15000, kBurstMs = 3000, kBurstCount = 4, kYieldMs = 20000, kRefuseAfter = 5,
           kBars = 2 * kBurstCount - 1,
           kStartLateMs = 2000,     // on a cluster that answers a Start all the same: a drawn gear waits in the send queue
           kConfirms = 3,           // so many answers to bars sent as a Start show that it does
           kSilentMs = 3000,        // no answer to our first shapes for so long: this cluster gives none, and every
                                    // later one is somebody else's. The dial is drawn so often that ours would hide them
           kStartMatchMs = 500 };   // a bar sent as a Start gets no answer: a later one is somebody else's (answers take 223 ms)

    Terminal() : kombi_(kKombiUsual), kombiSure_(false), inst_(0), slow_(false), starts_(true), trusted_(false), notNow_(false), noStateWord_(false), taken_(0),
                 navW_(0), navH_(0), sizeNewer_(false), moves_(0), stateUntil_(-1), hudPower_(-1), hudSaid_(-1), hudState_(0x10000), next_(0), matchedMs_(0), matchedTest_(-1), yieldUntil_(0), lastForeign_(-1), burstStart_(-1),
                 burstCount_(0), acks_(0), errors_(0), streak_(0), foreign_(0), sent_(0), lastAckMs_(-1), lastAnswerMs_(-1000),
                 drewMs_(-1), drewBeforeMs_(-1), bars_(0), waitsFrom_(-1),
                 barStarts_(false), barErrorSaid_(false), barConfirmed_(0),
                 firstShapeMs_(-1), shapesConfirmed_(0), shapeErrors_(0), shapeAcks_(0), startsRefused_(false),
                 wideW_(0), wideH_(0), scanSizedCount_(0), scanZeroCount_(0), scanRefused_(0), scanHud_(0), scanHudW_(0), scanHudH_(0), scanHudErr_(0) {
        memset(pend_, 0, sizeof pend_);
        memset(refusedAt_, 0, sizeof refusedAt_);
        memset(barMs_, 0, sizeof barMs_);
        memset(testAcks_, 0, sizeof testAcks_);
        memset(testErrors_, 0, sizeof testErrors_);
        memset(scanSized_, 0, sizeof scanSized_);
        memset(scanZero_, 0, sizeof scanZero_);
        lastAnswer_.fkt = 0;
    }

    uint16_t kombi() const { return kombi_; }
    bool kombiSure() const { return kombiSure_; }      // it has answered from there

    // which of the cluster's terminals is drawn into (cluster.hpp), on which transmission type, and whether the bar and the
    // shapes may go out as a Start. Another one than before has confirmed and refused nothing yet
    // trusted: what its state word says is known from cars
    void use(uint8_t inst, bool slow, bool starts, bool trusted) {
        if (inst == inst_ && slow == slow_ && starts == starts_ && trusted == trusted_) return;
        inst_ = inst; slow_ = slow; starts_ = starts; trusted_ = trusted;
        for (unsigned i = 0; i < unsigned(kPend); ++i) pend_[i].valid = false;
        streak_ = 0; lastAckMs_ = -1; notNow_ = noStateWord_ = false; taken_ = 0;
        memset(refusedAt_, 0, sizeof refusedAt_);
        yieldUntil_ = 0; burstStart_ = -1; burstCount_ = 0;
        drewMs_ = drewBeforeMs_ = -1;
        hudPower_ = -1; hudState_ = 0x10000; hudSaid_ = -1;
    }
    // the state word was asked for
    void stateAsked(long long now) { stateUntil_ = now + kStateAnswerMs; }

    void sent(const Out& m, long long now, int test = -1) {
        ++sent_;
        Pending& p = pend_[next_++ % kPend];
        p.fkt = m.fkt; p.inst = m.inst; p.inst0 = m.data.size() > 0 ? m.data[0] : 0; p.inst1 = m.data.size() > 1 ? m.data[1] : 0;
        p.test = int8_t(test);
        p.ms = now; p.used = false; p.valid = true;
        p.start = m.op == kOpStart;
        if (test >= 0) return;
        // with the bar hidden only the shapes say that drawings go out as a Start
        if (m.fkt == 0x227 || (isShape(m.fkt) && p.start)) barForm(p.start);
        if (p.start && isShape(m.fkt) && firstShapeMs_ < 0) firstShapeMs_ = now;
    }

    // one message of FBlock 0x82 from anyone
    void take(const In& m, long long now, Log& log) {
        // the size the cluster gives the navigation whenever a 6WA-extended's guidance moves between the HUD (184 x 94) and the
        // cluster (226 x 160): [01][height][width] (nbt_cluster navSize, an F82)
        if (m.fblock == kNavStd && m.fkt == kNavSize && m.op == kOpSetGet && m.src == kombi_ && m.data.size() >= 5) {
            const int h = m.data[1] << 8 | m.data[2], w = m.data[3] << 8 | m.data[4];
            if (h < 40 || h > 400 || w < 80 || w > 600 || (w == navW_ && h == navH_)) return;
            navW_ = w; navH_ = h; sizeNewer_ = true; ++moves_;
            char line[80];
            snprintf(line, sizeof line, "the navigation's drawing area is %d x %d now", w, h);
            log.line(line);
            return;
        }
        if (m.fblock != kTerminal || (m.inst != 0 && m.inst != kScanHudInst)) return;
        if ((m.src & 0xFF00u) != 0x0100u) return;            // only the cluster answers (0101, 0102 in some cars)
        if (m.inst == kScanHudInst && inst_ != kScanHudInst) {
            if (m.src != kombi_ || m.fkt != kImageGetSize) return;
            if (m.op == kOpResultAck && match(m, now) && matchedTest_ == kTestScan) {
                int w = 0, h = 0;
                if (parseSize(m, w, h)) {
                    scanHud_ = 1; scanHudW_ = w; scanHudH_ = h;
                    char line[96];
                    snprintf(line, sizeof line, "area test 3: 82/%02X area %02X is %d x %d", m.inst, byteAt(m, 1), w, h);
                    log.line(line);
                }
            } else if ((m.op == kOpErrorAck || m.op == kOpError) && match(m, now, true) && matchedTest_ == kTestScan) {
                scanHud_ = 2; scanHudErr_ = m.op == kOpError ? byteAt(m, 0) : byteAt(m, 2);
            }
            return;
        }
        if (!kombiSure_ && m.inst == 0 && (m.op == kOpResultAck || m.op == kOpStatus)) {
            if (m.src != kombi_) {
                char line[80];
                snprintf(line, sizeof line, "cluster answers from %04X, not %04X", m.src, kombi_);
                log.line(line);
            }
            kombi_ = m.src; kombiSure_ = true;
        }
        if (m.src != kombi_) return;
        // state word C01 from the cluster, a 6WB's from its HUD's terminal as well: bit 0x4000 says whether the HUD itself is
        // switched on in iDrive
        if (m.fkt == kStateWord && m.op == kOpStatus && m.data.size() >= 2) {
            const unsigned v = (unsigned(m.data[0]) << 8) | m.data[1];
            // ours: until an answer comes, and for a second after the first, as it comes once for every receiver
            const bool asked = now < stateUntil_;
            if (asked && now + kCopyMs < stateUntil_) stateUntil_ = now + kCopyMs;
            if (v == 0xFFFFu) { noStateWord_ = true; return; }   // none: such a cluster may want another transmission type
            const int on = (v & kHudOnBit) ? 1 : 0, was = hudPower_;
            // What a 6WA-full answers to this question is not known, so no answer to it empties a HUD that works. Its "off" counts
            // when the cluster tells it by itself and the bit was seen set before; an "on" always does
            if (trusted_ || on || (!asked && hudPower_ == 1)) hudPower_ = on;
            if (v == hudState_ && was == hudPower_) return;
            if (was == 0 && on) forgetRefusals();                // what it refused while it was off says nothing
            if ((v ^ hudState_) & kPlaceBits) { sizeNewer_ = false; ++moves_; }
            hudState_ = v; hudSaid_ = on;
            char line[96];
            snprintf(line, sizeof line, "HUD state C01 = %04X: HUD %s%s", v, on ? "on" : "off",
                     !on && hudPower_ != 0 ? " (drawn all the same)" : "");
            log.line(line);
            return;
        }
        if (m.inst != inst_) return;                 // a 6WB's own terminal: BMW draws there beside its HUD
        // "not now": four cars' clusters refuse every command on transmission type 0 so, and take type 4 (nbt_cluster)
        if (!slow_ && !acks_ && refusalCode(m) == kNotNow && match(m, now, true) && matchedTest_ < 0) { ++errors_; notNow_ = true; return; }
        // error 04, "no such operation", to a Start of ours: this cluster takes the bar and the shapes only as a
        // StartResultAck (F15 of 2026-12-28). An Error names no area, so the function and the time have to do
        if (m.op == kOpError && byteAt(m, 0) == kNoSuchOp && !startsRefused_ && startedLately(m.fkt, now)) {
            startsRefused_ = true;
            char line[120];
            snprintf(line, sizeof line, "the cluster does not take our %03X without confirmation: with confirmation from now on", m.fkt);
            log.line(line);
            barForm(false);    // errors still to come for what went out as a Start say nothing more
        }
        // a bar or a drawn gear sent as a Start asks for no answer: an error is said once, not five times a second
        if (barStarts_ && (m.fkt == 0x227 || m.fkt == 0x21D || m.fkt == 0x20E) && (m.op == kOpErrorAck || m.op == kOpError)) {
            if (!match(m, now, true) || matchedTest_ >= 0) return;  // somebody else's or an area test's
            ++errors_;
            // "no such operation" is about the form, not the shape: it must not switch the dial off
            if (isShape(m.fkt) && !(m.op == kOpError && byteAt(m, 0) == kNoSuchOp)) ++shapeErrors_;
            if (barErrorSaid_) return;
            barErrorSaid_ = true;
            char line[140];
            snprintf(line, sizeof line, "cluster error %X for our %03X without confirmation: %02X %02X %02X %02X (try "
                     "Diagnostics)", m.op, m.fkt, byteAt(m, 0), byteAt(m, 1), byteAt(m, 2), byteAt(m, 3));
            log.line(line);
            return;
        }
        // a picture's error names no area (0C 01: too long for its channel; 06 04: its file type): the function has to do
        if (m.fkt == kAddPicture && (m.op == kOpErrorAck || m.op == kOpError)) {
            const Pending* const p = waitingPicture(now);
            if (!p || p->test < 0) return;
            const int i = p->test;
            char line[120];
            snprintf(line, sizeof line, "area test %d: the picture for area %02X refused, error %X: %02X %02X %02X", i + 1, p->inst1, m.op,
                     byteAt(m, 0), byteAt(m, 1), byteAt(m, 2));
            log.line(line);
            ++testErrors_[i];
            return;
        }
        // a plain 6WA refuses C04 with Error (op F), which names no area: match the oldest pending scan query
        if (m.op == kOpError && m.fkt == kImageGetSize) {
            if (matchScanError(now)) ++scanRefused_;
            return;
        }
        if (m.op == kOpErrorAck || (m.op == kOpError && !starts_)) {
            if (match(m, now, true)) {
                if (matchedTest_ >= 0) {
                    if (matchedTest_ == kTestScan) { ++scanRefused_; return; }
                    if (++testErrors_[matchedTest_] > 12) return;
                    char line[120];
                    snprintf(line, sizeof line, "area test %d: area %02X refused %03X: %02X %02X %02X %02X", matchedTest_ + 1, byteAt(m, 1),
                             m.fkt, byteAt(m, 0), byteAt(m, 1), byteAt(m, 2), byteAt(m, 3));
                    log.line(line);
                    return;
                }
                ++errors_;
                if (m.op == kOpErrorAck && !byteAt(m, 0) && byteAt(m, 1) < unsigned(kAreas)) ++refusedAt_[byteAt(m, 1)];
                if (isShape(m.fkt)) ++shapeErrors_;      // a drawing refused says nothing about the texts
                else ++streak_;
                char line[120];
                snprintf(line, sizeof line, "cluster refused our %03X: %02X %02X %02X %02X (%u in a row)", m.fkt,
                         byteAt(m, 0), byteAt(m, 1), byteAt(m, 2), byteAt(m, 3), streak_);
                log.line(line);
            }
            return;
        }
        if (m.op != kOpResultAck) return;
        // the same answer twice within 100 ms is one answer heard by two receivers, not a second drawing. To the same
        // receiver it can be a second command's (a text in UTF-16, then in Latin-1): taken if one still waits
        const bool again = now - lastAnswerMs_ < 100 && m.fkt == lastAnswer_.fkt && m.data == lastAnswer_.data;
        if (again && m.dst != lastAnswer_.dst) return;
        if (!again) { lastAnswer_ = m; lastAnswerMs_ = now; }
        if (match(m, now)) {
            lastAnswerMs_ = now;                  // its copy for another receiver counts from here
            if (matchedTest_ >= 0) {
                if (matchedTest_ == kTestScan) {
                    if (m.fkt == kImageGetSize) heardScan(m, log);
                    return;
                }
                ++testAcks_[matchedTest_];
                if (m.fkt == kImageGetSize) heardSize(m, matchedTest_, log);
                if (m.fkt == kAddPicture) {
                    char line[96];
                    snprintf(line, sizeof line, "area test %d: the picture for area %02X confirmed after %lld ms", matchedTest_ + 1, byteAt(m, 1),
                             now - matchedMs_);
                    log.line(line);
                }
                return;
            }
            // nbt_cluster hears these answers too, and takes them for the iDrive navigation's
            if (m.fkt == 0x227 || isShape(m.fkt)) ourDrawing(now);
            ++acks_; streak_ = 0; lastAckMs_ = now;
            if (!byteAt(m, 0) && byteAt(m, 1) < unsigned(kAreas)) taken_ |= 1ull << byteAt(m, 1);
            if (isShape(m.fkt)) ++shapeAcks_;
            if (m.fkt == 0x227 && barStarts_ && ++barConfirmed_ == 10)   // a few may be nbt_cluster's own bars
                log.line("the cluster confirms the bar although not asked: the arrows may still come 20 s late");
            return;
        }
        if (again) return;
        const bool drawing = m.fkt == 0x21D || m.fkt == 0x20E || m.fkt == 0xC06 || m.fkt == 0x227 || m.fkt == 0xC09 ||
                             m.fkt == kAddPicture;
        if (!drawing) return;
        ++foreign_;
        drewBeforeMs_ = drewMs_; drewMs_ = now;
        if (burstStart_ < 0 || now - burstStart_ > kBurstMs) { burstStart_ = now; burstCount_ = 0; }
        if (++burstCount_ >= kBurstCount) {
            if (now >= yieldUntil_) log.line("someone else draws in the HUD (iDrive navigation or the phone's arrows): "
                                             "keeping away for 20 s after their last drawing");
            yieldUntil_ = now + kYieldMs;
            lastForeign_ = now;
        }
    }

    bool othersDraw(long long now) const { return now < yieldUntil_; }
    // two foreign drawings since then: one alone may be a stray result
    bool othersDrewSince(long long since) const { return drewBeforeMs_ >= 0 && drewBeforeMs_ >= since; }
    bool othersDrewOnceSince(long long since) const { return drewMs_ >= 0 && drewMs_ >= since; }
    // nbt_cluster takes our bar and shapes for the iDrive navigation and draws nothing for 20 s (its onMsg: four within its 3 s
    // window). Where its windows begin is not known: seven within 3 s put four into one of them. 1 s to spare
    bool arrowsWait(long long now) const { return waitsFrom_ >= 0 && now + 1000 < waitsFrom_ + kYieldMs; }
    // the phone's route is over: its arrows were the others, no 20 s more for them
    void forgetOthers() { yieldUntil_ = 0; burstStart_ = -1; burstCount_ = 0; }
    // the bar and the shapes ask for a confirmation from now on, also while the hidden bar is not sent
    void confirmationAsked() { barForm(false); }
    bool refused() const { return streak_ >= unsigned(kRefuseAfter); }
    void forgetRefusals() { streak_ = 0; }
    // iDrive's navigation drew in the last 30 min (its route may still run, quiet on a long road)
    bool othersDrewLately(long long now) const { return lastForeign_ >= 0 && now - lastForeign_ < 30 * 60000LL; }

    unsigned acks() const { return acks_; }
    long long lastAckMs() const { return lastAckMs_; }   // when the cluster last carried out a command of ours, -1 never
    bool startsRefused() const { return startsRefused_; }   // the bar and the shapes have to ask for a confirmation
    unsigned errors() const { return errors_; }
    unsigned shapeErrors() const { return shapeErrors_; }   // our polygons and swaps the cluster refused
    unsigned shapeAcks() const { return shapeAcks_; }       // and those it confirmed
    unsigned foreign() const { return foreign_; }
    // Diagnostics > Area test (area_test.hpp)
    enum { kStateWord = 0xC01, kHudOnBit = 0x4000, kImageGetSize = 0xC04, kAddPicture = 0xC05 };
    bool hudOff() const { return hudPower_ == 0; }
    // the last n commands never went out: an answer to one like them is somebody else's
    void neverSent(unsigned n) {
        for (unsigned i = 0; i < n && i < unsigned(kPend); ++i) pend_[(next_ - 1 - i) % kPend].valid = false;
    }
    void forgetHudPower() { hudPower_ = -1; hudState_ = 0x10000; hudSaid_ = -1; navW_ = navH_ = 0; sizeNewer_ = false; }
    // where a 6WA-extended shows the guidance, and with it our fields: 0 the HUD, 1 the cluster itself, -1 not known. Bit 0x0004 of
    // the state word means the cluster, unless 0x0001 is set as well (logisk). An F33 tells no new word when the guidance
    // moves, only the size: the newer one counts (nbt_cluster placeWord)
    int place() const {
        const int bySize = navW_ ? (navW_ <= 200 && navH_ <= 120 ? 0 : 1) : -1;
        return sizeNewer_ || hudState_ > 0xFFFFu ? bySize : (hudState_ & 0x0005) == 0x0004 ? 1 : 0;
    }
    unsigned moves() const { return moves_; }       // how often that may have changed
    int hudSaid() const { return hudSaid_; }        // what the state word last said: -1 nothing, 0 off, 1 on
    bool notNow() const { return notNow_; }         // our commands on transmission type 0 refused with error 41
    bool noStateWord() const { return noStateWord_; }
    // has the cluster carried out a command for this area, and how often has it refused one?
    bool tookArea(unsigned area) const { return area < unsigned(kAreas) && (taken_ >> area & 1); }
    unsigned refusedArea(unsigned area) const { return area < unsigned(kAreas) ? refusedAt_[area] : 0; }
    unsigned testAcks(int i) const { return testAcks_[i]; }
    unsigned testErrors(int i) const { return testErrors_[i]; }
    void forgetTest(int i) { testAcks_[i] = testErrors_[i] = 0; }
    void resetScan() {
        scanSizedCount_ = scanZeroCount_ = scanRefused_ = 0;
        scanHud_ = scanHudW_ = scanHudH_ = scanHudErr_ = 0;
    }
    void logScanSummary(Log& log) const {
        const unsigned total = unsigned(kScanLast - kScanFirst + 1);
        const unsigned answered = scanSizedCount_ + scanZeroCount_ + scanRefused_;
        const unsigned silent = answered < total ? total - answered : 0;
        std::string sized, zero;
        for (unsigned i = 0; i < scanSizedCount_ && i < 12; ++i) {
            char b[8]; snprintf(b, sizeof b, "%s%02X", i ? " " : "", scanSized_[i]); sized += b;
        }
        for (unsigned i = 0; i < scanZeroCount_ && i < 16; ++i) {
            char b[8]; snprintf(b, sizeof b, "%s%02X", i ? " " : "", scanZero_[i]); zero += b;
        }
        if (scanZeroCount_ > 16) zero += " ..";
        char hudPart[48];
        if (scanHud_ == 1) snprintf(hudPart, sizeof hudPart, "82/%02X %d x %d", int(kScanHudInst), scanHudW_, scanHudH_);
        else if (scanHud_ == 2) snprintf(hudPart, sizeof hudPart, "82/%02X refused (%02X)", int(kScanHudInst), scanHudErr_);
        else snprintf(hudPart, sizeof hudPart, "82/%02X silent", int(kScanHudInst));
        char line[240];
        snprintf(line, sizeof line, "area test 3: scan 01..3F: %u sized%s%s%s, %u zero%s%s%s, %u refused, %u silent; %s",
                 scanSizedCount_, sized.empty() ? "" : " (", sized.c_str(), sized.empty() ? "" : ")",
                 scanZeroCount_, zero.empty() ? "" : " (", zero.c_str(), zero.empty() ? "" : ")",
                 scanRefused_, silent, hudPart);
        log.line(line);
    }
    bool wideSize(int& w, int& h) const {
        if (!wideW_) return false;
        w = wideW_; h = wideH_;
        return true;
    }
    unsigned sentCount() const { return sent_; }

private:
    struct Pending { uint16_t fkt; uint8_t inst, inst0, inst1; int8_t test; long long ms; bool used, valid, start; };
    void heardSize(const In& m, int test, Log& log) {
        int w = 0, h = 0;
        if (!parseSize(m, w, h)) return;
        char line[80];
        snprintf(line, sizeof line, "area test %d: area %02X is %d x %d", test + 1, byteAt(m, 1), w, h);
        log.line(line);
        if (w >= 16 && h >= 16 && w <= 2000 && h <= 2000) { wideW_ = w; wideH_ = h; }
    }
    void heardScan(const In& m, Log& log) {
        int w = 0, h = 0;
        if (!parseSize(m, w, h)) return;
        const uint8_t area = uint8_t(byteAt(m, 1));
        if (w > 0 || h > 0) {
            if (scanSizedCount_ < 64) scanSized_[scanSizedCount_] = area;
            ++scanSizedCount_;
            char line[80];
            snprintf(line, sizeof line, "area test 3: 82/00 area %02X is %d x %d", area, w, h);
            log.line(line);
            if ((area == kWideA || area == kWideB) && w >= 16 && h >= 16 && w <= 2000 && h <= 2000) { wideW_ = w; wideH_ = h; }
        } else {
            if (scanZeroCount_ < 64) scanZero_[scanZeroCount_] = area;
            ++scanZeroCount_;
        }
    }
    bool matchScanError(long long now) {
        for (unsigned i = 0; i < kPend; ++i) {
            Pending& p = pend_[(next_ + i) % kPend];
            if (!p.valid || p.used || p.inst != 0 || p.test != kTestScan || p.fkt != kImageGetSize || now - p.ms >= kMatchMs) continue;
            p.used = true;
            return true;
        }
        return false;
    }
    enum { kNoSuchOp = 0x04, kAreas = 64, kStateAnswerMs = 10000, kCopyMs = 1000, kPlaceBits = 0x4005 };
    static bool isShape(uint16_t fkt) { return fkt == 0x21D || fkt == 0x20E; }
    bool startedLately(uint16_t fkt, long long now) const {
        for (unsigned i = 0; i < kPend; ++i)
            if (pend_[i].valid && pend_[i].test < 0 && pend_[i].start && pend_[i].fkt == fkt && now - pend_[i].ms < kStartLateMs) return true;
        return false;
    }
    void barForm(bool starts) {
        if (starts == barStarts_) return;
        barStarts_ = starts; barErrorSaid_ = false; barConfirmed_ = 0;
    }
    void ourDrawing(long long now) {
        barMs_[bars_++ % kBars] = now;
        const long long oldest = barMs_[bars_ % kBars];
        if (bars_ >= unsigned(kBars) && now - oldest <= kBurstMs) waitsFrom_ = oldest;
    }
    static unsigned byteAt(const In& m, size_t i) { return i < m.data.size() ? m.data[i] : 0; }
    long long matchMs(const Pending& p) const {
        return slow_ ? int(kSlowMatchMs) : !p.start ? kMatchMs : barConfirmed_ >= unsigned(kConfirms) ? kStartLateMs : kStartMatchMs;
    }
    // the oldest picture of ours without an answer, now answered; 0 when there is none
    const Pending* waitingPicture(long long now) {
        Pending* first = 0;
        for (unsigned i = 0; i < kPend; ++i) {
            Pending& p = pend_[i];
            if (p.valid && !p.used && p.fkt == kAddPicture && now - p.ms < kMatchMs && (!first || p.ms < first->ms)) first = &p;
        }
        if (first) first->used = true;
        return first;
    }
    bool match(const In& m, long long now, bool error = false) {
        const bool silent = !error && isShape(m.fkt) && shapesConfirmed_ < unsigned(kConfirms) && firstShapeMs_ >= 0 &&
                            now - firstShapeMs_ >= kSilentMs;
        // an Error answers a Start (a StartResultAck gets an ErrorAck), and holds an error code where others name the area
        const bool toStart = m.op == kOpError;
        for (unsigned i = 0; i < kPend; ++i) {
            Pending& p = pend_[(next_ + i) % kPend];     // the oldest first
            if (!p.valid || p.used || p.inst != m.inst || p.fkt != m.fkt || now - p.ms >= matchMs(p) || (silent && p.start)) continue;
            if (toStart ? (!p.start && p.inst == 0 && starts_) : m.data.size() >= 2 && (m.data[0] != p.inst0 || m.data[1] != p.inst1)) continue;
            p.used = true; matchedMs_ = p.ms; matchedTest_ = p.test;
            if (p.test < 0 && p.start && !error && isShape(m.fkt)) ++shapesConfirmed_;
            return true;
        }
        return false;
    }

    uint16_t kombi_;
    bool kombiSure_;
    uint8_t inst_;                       // use()
    bool slow_, starts_, trusted_;
    bool notNow_, noStateWord_;
    unsigned long long taken_;           // bit n: a command for area n was carried out
    unsigned refusedAt_[kAreas];
    int navW_, navH_;                    // the navigation's drawing area, 0 not told
    bool sizeNewer_;                     // ... after the state word last changed
    unsigned moves_;
    long long stateUntil_;               // a state word up to then may be the answer to our question
    int hudPower_;                       // C01 bit 0x4000: -1 unknown, 0 off, 1 on
    int hudSaid_;                        // the same, also where it is not taken for sure
    unsigned hudState_;                  // last C01 state word heard from the cluster
    Pending pend_[kPend];
    unsigned next_;
    long long matchedMs_;                // when the command of the last match() was sent
    int matchedTest_;                    // the area test of the last match(), -1 normal
    long long yieldUntil_, lastForeign_, burstStart_;
    unsigned burstCount_, acks_, errors_, streak_, foreign_, sent_;
    long long lastAckMs_;
    In lastAnswer_;
    long long lastAnswerMs_;
    long long drewMs_, drewBeforeMs_;    // the last two foreign drawings, -1 none
    long long barMs_[kBars];             // when the cluster answered our last bars and shapes
    unsigned bars_;
    long long waitsFrom_;                // nbt_cluster keeps away for 20 s from here at least, -1 never
    bool barStarts_, barErrorSaid_;      // the bar goes out as a Start; the cluster's error to it was logged
    unsigned barConfirmed_;
    long long firstShapeMs_;             // when a shape first went out as a Start, -1 never
    unsigned shapesConfirmed_, shapeErrors_, shapeAcks_;
    bool startsRefused_;
    unsigned testAcks_[kTestCount], testErrors_[kTestCount];
    int wideW_, wideH_;
    uint8_t scanSized_[64], scanZero_[64];
    unsigned scanSizedCount_, scanZeroCount_, scanRefused_;
    int scanHud_, scanHudW_, scanHudH_, scanHudErr_;
};

// ---- the commands ---------------------------------------------------------------------------------------------------

// the commands, byte for byte as nbt_cluster sends them: StartResultAck, transmission type 0 (on 4 the cluster's answers
// came up to 3.3 s late), each payload starting with the area
inline Out terminal(uint16_t kombi, uint16_t fkt, const std::vector<uint8_t>& data) {
    Out m;
    m.dst = kombi; m.fblock = kTerminal; m.inst = 0; m.fkt = fkt; m.op = kOpStartResultAck; m.tx = 0; m.varTag = 1;
    m.data = data;
    return m;
}
inline Out visible(uint16_t kombi, unsigned area, bool on) {
    std::vector<uint8_t> b; put16(b, area); b.push_back(on ? 1 : 0); return terminal(kombi, 0x204, b);
}
inline Out clear(uint16_t kombi, unsigned area) { std::vector<uint8_t> b; put16(b, area); return terminal(kombi, 0x220, b); }
// ack: as nbt_cluster sends it. Without it a plain Start, as BMW's navigation sends the HUD's line colour (nbt_cluster
// sendTo): no answer goes over MOST, so nbt_cluster does not take our bar for the iDrive navigation. The F15 of
// 2026-12-28 refused it (Terminal::startsRefused)
inline Out bar(uint16_t kombi, unsigned area, int value, bool ack) {
    std::vector<uint8_t> b; put16(b, area);
    b.push_back(0); b.push_back(0); b.push_back(uint8_t(value >> 8)); b.push_back(uint8_t(value));   // i32
    b.push_back(2);
    Out m = terminal(kombi, 0x227, b);
    if (!ack) m.op = kOpStart;
    return m;
}
// the bar's range, 0 to 255: BMW's navigation sets it when it makes its areas, and where it never did the bar stays an empty
// frame (nbt_cluster barRange)
inline Out barRange(uint16_t kombi, unsigned area) {
    static const uint8_t range[] = {1, 0, 0, 0, 0, 0, 0, 0, 0, 255, 0, 0, 0, 0, 1, 0};
    std::vector<uint8_t> b; put16(b, area); b.insert(b.end(), range, range + sizeof range);
    return terminal(kombi, 0x229, b);
}
// a 6WB HUD's guiding step: 2 puts the number left of the drawing, 1 would move its unit under the small symbol
inline Out guidingStep(uint16_t kombi, unsigned area, uint8_t step) {
    std::vector<uint8_t> b; put16(b, area); put16(b, area); b.push_back(step);
    return terminal(kombi, 0xC07, b);
}
// the colour HUD's texts in UTF-16BE: [area][00][text][00 00] (SFGtoha's F15 showed the distance so)
inline Out textUtf16(uint16_t kombi, unsigned area, const std::string& ascii) {
    std::vector<uint8_t> b; put16(b, area); b.push_back(0);
    for (size_t i = 0; i < ascii.size(); ++i) put16(b, (unsigned char)ascii[i]);
    put16(b, 0);
    return terminal(kombi, 0x210, b);
}
// ... and in Latin-1: [area][01][text][00] (Rainer's F11 got the distance so too)
inline Out textLatin1(uint16_t kombi, unsigned area, const std::string& ascii) {
    std::vector<uint8_t> b; put16(b, area); b.push_back(1);
    for (size_t i = 0; i < ascii.size(); ++i) b.push_back((uint8_t)ascii[i]);
    b.push_back(0);
    return terminal(kombi, 0x210, b);
}
// RG_GuidanceActive to the cluster, as nbt_cluster sends it for its guidance-active option (BainHAMMER, discussion 69)
inline Out guidance(uint16_t kombi, bool on) {
    Out m;
    m.dst = kombi; m.fblock = kNavStd; m.inst = 0; m.fkt = 0x276; m.op = kOpStatus; m.tx = 0; m.varTag = 2;
    m.data.push_back(on ? 1 : 0);
    return m;
}
// one filled shape, the colour it gets, and the swap of the two drawing areas, as nbt_cluster draws its arrows
inline Out polygon(uint16_t kombi, unsigned area, unsigned item, const Shape& s, bool ack) {
    std::vector<uint8_t> b; put16(b, area); put16(b, item); b.push_back(3); b.push_back(uint8_t(s.size()));
    for (size_t i = 0; i < s.size(); ++i) { put16(b, unsigned(s[i].x)); put16(b, unsigned(s[i].y)); }
    Out m = terminal(kombi, 0x21D, b);
    if (!ack) m.op = kOpStart;
    return m;
}
inline Out style(uint16_t kombi, uint16_t fkt, unsigned area, uint8_t value) {
    std::vector<uint8_t> b; put16(b, area); b.push_back(value); return terminal(kombi, fkt, b);
}
inline Out swap(uint16_t kombi, unsigned from, unsigned to, bool ack) {
    std::vector<uint8_t> b; put16(b, from); put16(b, to);
    Out m = terminal(kombi, 0x20E, b);
    if (!ack) m.op = kOpStart;
    return m;
}
// a picture into an area; number: 1 to 200; x and y are signed 16-bit offsets; tx 0 default, tx 3 for Frame 3 0x15
inline Out picture(uint16_t kombi, unsigned area, uint8_t number, const std::vector<uint8_t>& packed,
                   int x = 0, int y = 0, uint8_t fileType = kFormatRaw, uint32_t tx = 0) {
    std::vector<uint8_t> b; put16(b, area); put16(b, unsigned(x) & 0xFFFFu); put16(b, unsigned(y) & 0xFFFFu);
    b.push_back(fileType); b.push_back(1); b.push_back(1); b.push_back(number);      // file type, part 1 of 1
    b.insert(b.end(), packed.begin(), packed.end());
    Out m = terminal(kombi, Terminal::kAddPicture, b);
    m.tx = tx;
    return m;
}
// how large an area is, asked as nbt_cluster does (inst 0 = 82/00, inst 2 = 82/02)
inline Out askSize(uint16_t kombi, unsigned area, uint8_t inst = 0) {
    Out m = style(kombi, Terminal::kImageGetSize, area, 1);
    m.inst = inst;
    return m;
}
inline Out getEngineSpeed(uint16_t to) {
    Out m;
    m.dst = to; m.fblock = kVehicle; m.inst = 0; m.fkt = kEngineSpeed2; m.op = kOpGet; m.tx = 0; m.varTag = 1;
    return m;
}

// the number shown: to 10 rpm, so the last digit does not flicker
inline std::string rpmText(int rpm) {
    char b[16];
    snprintf(b, sizeof b, "%d", (rpm + 5) / 10 * 10);
    return b;
}
inline int barValue(int rpm, int maxRpm) {
    if (rpm <= 0) return 0;
    if (rpm >= maxRpm) return 255;
    return int((long long)rpm * 255 / maxRpm);
}

// where the recognised cluster is kept (cluster_store.hpp)
class ClusterStore {
public:
    virtual ~ClusterStore() {}
    // other: not the kind of cluster this install has drawn on, so every proof of its drawing goes first. False: not written
    virtual bool save(const Cluster& c, bool other) = 0;
};

// ---- the app -------------------------------------------------------------------------------------------------------

class App {
public:
    enum State { kListening, kDrawing, kAside, kStopped };
    enum { kFreshMs = 1000, kEveryMs = 200, kRefreshMs = 3000, kGetAfterMs = 30000, kGetEveryMs = 20000, kGetMax = 3,
           kAnswerMs = 5000,     // commands go out at least every 3 s while drawing (kRefreshMs)
           kNavHoldMs = 5000,    // the rpm comes back this long after the phone's route ended
           kQuietMs = 3000,      // a route began: nothing sent, the fields hidden only if nobody drew by then
           kLateMs = 2000,       // a first answer that comes later than this: what was sent before may be lost
           kAgainMs = 5000, kAgainMax = 3,   // refused before anything was ever confirmed: tried again, so often
           kDialEveryMs = 300,   // the dial, once what was sent before is out: about 11 commands of 15 ms
           kDialErrors = 2,      // so many refused shapes: the bar comes back
           kGearAfterMs = 1000,  // the gear is drawn this long after the fields were shown, not in the same burst
           kSizeMs = 1500,       // the area test waits so long for an area's size
           kPictureSumMs = 8000, // a picture is slow: up to 830 ms for one on nbt-aacp's car
           kFrame3WaitMs = 1000, // both frames stay off ~1 s before Frame 3 swap (PR 462: < 300 ms stayed dark)
           kRestMs = 3000,       // an area hidden and shown again at once can stay dark (nbt-aacp, PR 462)
           kTestSumMs = 3000,    // and counts the answers so long after its drawing
           kAgainAfterMs = 30000,// the rpm was away for so long: the ignition was off, the cluster is asked again
           kStateAgainMs = 60000,// a HUD said to be off: asked again so often, not every cluster tells the change
           kMovedMs = 300,       // the guidance moved: drawn again so much later
           kMovedRestMs = 10000, // and not more often than this
           kHoldMs = 5000, kHoldMaxMs = 60000,   // it moved away as soon as we drew: a longer pause each time
           kSlowEveryMs = 1000,  // on transmission type 4 answers take up to 3.3 s: fewer commands there
           kSlowDialEveryMs = 3000, kSlowAnswerMs = 10000, kSlowLateMs = 6000,
           kNoticeMs = 1000 };   // nbt_cluster looks every 100 ms, we too: it may have drawn before we noticed
    // whether the cluster carries out what we send: a HUD it does not know may leave every command unanswered
    enum Answer { kAwaited, kAnswered, kNoAnswer };

    App(const Options& o, Sink& sink, Log& log)
        : o_(o), sink_(sink), log_(log), cluster_(k6waFull), l_(&kF15), store_(0), recognises_(false), saveTried_(false),
          wasDown_(false), assumed_(false), planeW_(kPlaneW), planeH_(kPlaneH), planePair_(false), planeShown_(0), moves_(0), againMs_(-1), movedMs_(-1),
          holdMs_(0), holdUntil_(-1), stateMs_(-1), state_(kListening), shown_(false), linkSince_(-1), lastDraw_(-1),
          lastRefresh_(-1), shownRpm_(), shownBar_(-1), guidanceOn_(false), gets_(0), lastGet_(-1),
          drawingSince_(-1), navMs_(-1), quietSince_(-1), routeText_(false),
          drawn_(0), gearSeen_(0), gear_(0), leverOn_(false), letter_(0), modeSeen_(0), driveMode_(0), shownAt_(-1), answer_(kAwaited),
          why_(o.draw ? "start" : "switched off"), guard_(0), gearGuard_(0), dialGuard_(0), sportGuard_(0), refused_(false),
          gearRefused_(false), dialRefused_(false), sportRefused_(false), lit_(-1), dialMs_(-1), barHidden_(false), errorsBefore_(0),
          confirmed_(false), redraw_(false), again_(0), refusedMs_(-1),
          sportTextHidden_(false), wideHiddenMs_(-1), scanNext_(0), scanHudSent_(false), frame3PrepMs_(-1), frameSwapped_(false), undoWaits_(false) {
        for (int i = 0; i < kTestCount; ++i) { const Test none = {false, false, false, false, 0}; test_[i] = none; }
        char line[160];
        snprintf(line, sizeof line, "options: %s%s%s, full bar at %d rpm, stops after %d min",
                 o.draw ? "draw the rpm in the HUD" : "HUD rpm off (nothing is sent)",
                 o.guidanceActive ? ", route guidance active while drawing" : "",
                 o.getRpm ? ", may ask for EngineSpeed2" : "", o.maxRpm, o.minutes);
        log_.line(line);
    }

    // the cluster is asked which one it is before anything is drawn (cluster.hpp). Without this call it is taken for the 6WA-full.
    // stored: the type of an earlier start, if any; proven: this install's drawing is proven
    void recognise(const Cluster& stored, bool proven, ClusterStore* store) {
        recognises_ = true; store_ = store; stored_ = stored;
        // without a stored type every proof there is belongs to a 6WA-full: any other is stored before it is drawn
        cluster_ = stored.type == kClusterUnknown ? Cluster(k6waFull) : stored;
        useLayout();
        rec_.remember(stored, proven);
        rec_.begin();
    }
    const Cluster& cluster() const { return cluster_; }
    const Recogniser& recogniser() const { return rec_; }

    // on the main thread, for each message the callback thread queued
    void take(const In& m, long long now) {
        feed_.take(m, now, log_);
        if (recognises_) rec_.take(m, now, log_);
        term_.take(m, now, log_);
    }

    // the draw switch (the installed service reads its draw file twice a second)
    void setDraw(bool on) {
        if (on == o_.draw) return;
        o_.draw = on;
        log_.line(on ? "HUD rpm switched on" : "HUD rpm switched off");
        if (!on) return;
        // switched on again is one more try: after a refusal nothing is sent, so nothing else could end it
        term_.forgetRefusals();
        again_ = 0; refusedMs_ = -1; saveTried_ = false;
        if (recognises_ && !rec_.known()) rec_.begin();
        refused_ = gearRefused_ = dialRefused_ = sportRefused_ = false;
    }
    bool drawing() const { return o_.draw; }
    // may the gearbox be asked for the lever now? Only for a gear that is in the HUD, with the engine running
    bool wantsLever() const { return state_ == kDrawing && o_.gear && gear_ >= '1' && gear_ <= '8' && feed_.rpm() >= 400; }
    bool shown() const { return shown_; }      // our fields stand in the HUD: a stop still has to hide them
    bool guardFailed() const { return refused_; }   // the draw guard's mark could not be written: nothing is drawn

    // the checkbox in Diagnostics (its file, read as the draw file): the bar with or without confirmation
    void setBarAck(bool on) {
        if (on == o_.barAck) return;
        o_.barAck = on;
        log_.line(on ? "bar: with confirmation (Diagnostics)" : "bar: without confirmation");
    }

    // Layout: the HUD style; Display options > Max rpm: a full bar's rpm
    void setGear(char design) {
        if (design == o_.gear) return;
        o_.gear = design;
        log_.line(design == 'A' ? "gear: as text (Text)" : design == 'B' ? "gear: drawn large (Large)" :
                  design == 'C' ? "gear: in the rpm dial (Dial)" : design == 'D' ? "gear: M-style rev band (Sport)" :
                  "gear: not shown");
    }
    void setMaxRpm(int rpm) {
        if (rpm == o_.maxRpm) return;
        o_.maxRpm = rpm;
        char line[48]; snprintf(line, sizeof line, "full bar at %d rpm", rpm); log_.line(line);
    }

    // Diagnostics > Area test: one of its three checkboxes (area_test.hpp)
    void setTest(int i, bool on) {
        if (i < 0 || i >= kTestCount || on == test_[i].on) return;
        test_[i].on = on;
        char line[120];
        snprintf(line, sizeof line, "area test %d (%s): %s", i + 1, testName(i), on ? "ticked" : "unticked");
        log_.line(line);
    }

    // the installed service's draw guard (draw_guard.hpp): asked before the HUD is first written to in a run
    void setGuard(DrawGuard* guard) { guard_ = guard; }
    // the same for the drawn gear (design B): shapes and swaps, which the rpm's proof says nothing about
    void setGearGuard(DrawGuard* guard) { gearGuard_ = guard; }
    // and for the dial (design C), which is drawn over and over
    void setDialGuard(DrawGuard* guard) { dialGuard_ = guard; }
    // and for Sport (design D), which sends about twice as much as the dial: the dial's proof says nothing about it
    void setSportGuard(DrawGuard* guard) { sportGuard_ = guard; }
    // none of them counts as drawn in the second area test 2 waits with frame 1 off: nothing is seen or redrawn then
    bool gearDrawn() const { return state_ == kDrawing && frame3PrepMs_ < 0 && drawn_ > 0 && drawn_ < kDialKey; }
    bool dialDrawn() const { return state_ == kDrawing && frame3PrepMs_ < 0 && drawn_ >= kDialKey && drawn_ < kSportKey; }
    bool sportDrawn() const { return state_ == kDrawing && frame3PrepMs_ < 0 && drawn_ >= kSportKey; }
    bool frameSwapped() const { return frameSwapped_; }      // area test 2 has frame 3 over frame 1
    bool framesToRestore() const { return frameSwapped_ || frame3PrepMs_ >= 0; }   // area test 2 still has to be undone

    void step(const World& w, long long now) {
        if (w.listening) feed_.summary(now, log_); else feed_.pause();
        if (state_ == kStopped) return;
        if (w.linkUp && linkSince_ < 0) linkSince_ = now;
        if (!w.linkUp) linkSince_ = -1;
        if (!w.linkUp || w.hmiDown) term_.forgetHudPower();
        // the network was away, or the ignition: another look at the cluster. What was known holds until it answers
        const bool down = !w.linkUp || w.hmiDown || (feed_.rpmMs() >= 0 && now - feed_.rpmMs() > kAgainAfterMs);
        if (recognises_ && wasDown_ && !down && rec_.looked()) rec_.begin();
        wasDown_ = down;
        // iDrive went down or the link was lost during area test 2, when nothing could be sent: undone first of all
        if (framesToRestore() && !shown_ && w.linkUp && !w.hmiDown) {
            log_.line("area test 2: frame 1 put back, the test had been cut off");
            restoreFrames(now);
            // nothing of ours is drawn after this: the old rpm in frame 1 goes too, as hide() would have done
            if ((w.stop || !o_.draw || refused_) && !w.navActive && !term_.othersDrewLately(now))
                send(visible(term_.kombi(), kFrame1, false), now);
        }
        if (w.stop) {
            if (shown_ && w.linkUp && !w.hmiDown) leave(now);
            enter(kStopped, "stop asked", now);
            return;
        }
        maybeGet(w, now);
        heardGear(w.gear);
        heardMode(w.driveMode);
        heardLetter(w.leverOn, w.letter);
        if (!o_.draw || refused_) {
            if (shown_ && w.linkUp && !w.hmiDown) leave(now);
            shown_ = false; quietSince_ = -1;
            enter(kListening, refused_ ? "the draw guard's mark could not be written" : "switched off", now);
            return;
        }
        if (w.navActive) {
            if (navMs_ < 0 && w.linkUp && !w.hmiDown) cutRedraw(now);
            navMs_ = now;
        } else if (navMs_ >= 0 && now - navMs_ >= kNavHoldMs) { navMs_ = -1; term_.forgetOthers(); }
        tryAgain(now);
        const char* why = 0;
        bool phone = false, others = false, askOther = false, askState = false;
        if (!w.linkUp) why = "no MOST link";
        else if (w.hmiDown) why = "iDrive is restarting";
        else if (w.settling) why = "just switched on";
        else if (term_.refused() && !term_.hudOff()) {
            why = "the cluster refuses our commands";
            askOther = looksOther() && navMs_ < 0 && !term_.othersDraw(now) && feed_.rpmMs() >= 0 && now - feed_.rpmMs() <= kFreshMs;
        }
        else if (navMs_ >= 0) { why = "the phone guides"; phone = true; }
        else if (term_.othersDraw(now)) { why = "someone else draws"; others = true; }
        else if (term_.hudOff()) {                               // after those two: their fields are not hidden
            why = "HUD is switched off";
            if (stateMs_ < 0) stateMs_ = now;
            const bool due = (cluster_.guidanceMoves() && term_.moves() != moves_) || now - stateMs_ >= kStateAgainMs;
            // also while the type is asked for anew (the ignition was off): that ends with the state word, and nothing else would
            askState = recognises_ && feed_.rpmMs() >= 0 && now - feed_.rpmMs() <= kFreshMs;
            if (askState && rec_.known() && due) { moves_ = term_.moves(); stateMs_ = now; rec_.wantState(); }
        }
        else if (feed_.rpmMs() < 0) why = "no rpm heard yet";
        else if (now - feed_.rpmMs() > kFreshMs) why = "rpm not fresh";
        if (recognises_ && (!why || askOther || askState)) {
            const char* const cluster = askCluster(now);
            if (!why || (askOther && !term_.refused())) why = cluster;     // other fields than those it refused
        }
        if (why) {
            // iDrive down or no link: send nothing at all, the state is lost anyway
            if (shown_ && w.linkUp && !w.hmiDown) {
                if (phone && quietSince_ < 0) { quietSince_ = now; routeStart(now); }
                if (phone && !othersTook() && now - quietSince_ < kQuietMs) {   // quiet: "Route start" or the last rpm stands
                    if (framesToRestore()) eraseTest(kTestFrame3, now, true);   // in frame 1, which area test 2 hides or covers
                    enter(kAside, why, now);
                    return;
                }
                if (others) letGo(now);
                else leave(now);
            }
            shown_ = false; quietSince_ = -1;
            enter(kAside, why, now);
            return;
        }
        // hidden just now on a slow bus: shown again once those commands are out, so that switching to and fro cannot
        // fill the send queue
        if (!shown_ && sink_.waiting()) return;
        if (!shown_ && guard_ && !guard_->open()) {
            // no mark on flash, no drawing: a drawing that took the head unit down could not be told apart
            refused_ = true;
            log_.line("draw guard: draw-attempt could not be written, the HUD stays empty until it is switched on again");
            enter(kListening, "the draw guard's mark could not be written", now);
            return;
        }
        if (!shown_) show(now);
        enter(kDrawing, "drawing", now);
        update(now);
        checkAnswer(now);
    }

    State state() const { return state_; }
    const char* why() const { return why_; }
    const VehicleFeed& feed() const { return feed_; }
    const Terminal& terminal() const { return term_; }

    // how the bar and the shapes go out, for the page
    Confirm confirm() const { return term_.startsRefused() || !cluster_.startsTried() ? kConfirmNeeded : o_.barAck ? kConfirmChosen : kConfirmOff; }

    // one line for /fs/ram3/nbthud-status
    std::string status(long long now) const {
        static const char* const names[] = {"off", "drawing", "aside", "stopped"};
        char b[320];
        const long long age = feed_.rpmMs() < 0 ? -1 : now - feed_.rpmMs();
        snprintf(b, sizeof b, "code=%d confirm=%d cluster=%d asked=%d hud=%d state=%s why=%s rpm=%d rpm_age_ms=%lld rpm_msgs=%u kinds=%d kombi=%04X sent=%u acks=%u "
                 "refused=%u foreign=%u", int(code()), int(confirm()), clusterShown(), int(asked()), int(hudSeen()), names[state_], why_,
                 feed_.rpm(), age, feed_.rpmCount(), feed_.kinds(), term_.kombi(), term_.sentCount(), term_.acks(),
                 term_.errors(), term_.foreign());
        return b;
    }

    Code code() const {
        if (state_ == kStopped) return kCodeStopped;
        if (state_ == kDrawing)   // "showing" only once the cluster confirmed it
            return answer_ == kAnswered ? kCodeDrawing : answer_ == kNoAnswer ? kCodeNoAnswer : kCodeStarting;
        if (state_ == kListening) return kCodeListening;
        if (!strcmp(why_, "HUD is switched off")) return kCodeHudOff;
        if (!strcmp(why_, "the phone guides")) return kCodePhone;
        if (!strcmp(why_, "someone else draws")) return kCodeOthers;
        if (!strcmp(why_, "no rpm heard yet")) return kCodeNoRpm;
        if (!strcmp(why_, "rpm not fresh")) return kCodeRpmStale;
        if (!strcmp(why_, "the cluster refuses our commands")) return kCodeRefused;
        if (!strcmp(why_, "iDrive is restarting")) return kCodeHmiDown;
        if (!strcmp(why_, "no MOST link")) return kCodeNoLink;
        if (!strcmp(why_, kWhyAsking)) return kCodeAsking;
        if (!strcmp(why_, kWhyUnknown)) return kCodeNoCluster;
        if (!strcmp(why_, kWhyNoHud)) return kCodeNoHud;
        if (!strcmp(why_, kWhyNotSaved)) return kCodeNotSaved;
        if (!strcmp(why_, kWhyInCluster)) return kCodeInCluster;
        return kCodeStarting;
    }

    // for the page (codes.hpp): what is known of the cluster, from when, and its HUD
    int clusterShown() const { return !recognises_ || rec_.known() || assumed_ || stored_.type != kClusterUnknown ? int(cluster_.type) : int(kClusterUnknown); }
    Asked asked() const { return !recognises_ || rec_.known() ? kAskedKnown : rec_.gaveUp() ? kAskedNoAnswer : rec_.looked() ? kAskedNow : kAskedNot; }
    HudSeen hudSeen() const {
        if (clusterShown() && !hasHud(cluster_.type)) return kHudNone;
        if (cluster_.guidanceMoves() && term_.hudSaid() == 1 && term_.place() == 1) return kHudInCluster;
        return term_.hudSaid() < 0 ? kHudNotSaid : term_.hudSaid() ? kHudOn : kHudOff;
    }

private:
    static const char* const kWhyAsking;
    static const char* const kWhyUnknown;
    static const char* const kWhyNoHud;
    static const char* const kWhyNotSaved;
    static const char* const kWhyInCluster;

    void useLayout() {
        l_ = &layoutOf(cluster_.type);
        term_.use(l_->inst, cluster_.slow, cluster_.startsTried(), cluster_.type == k6waExtended || cluster_.type == k6wb);
    }
    // one question to the cluster when one is due, and what its answers change. 0: its HUD is there to be drawn into
    const char* askCluster(long long now) {
        // error 41 may also be said once in between: never where a command on type 0 was carried out
        if (!cluster_.slow && term_.acks() && rec_.slow()) rec_.setFast();
        Out q;
        if (rec_.step(now, term_.kombi(), term_.kombiSure(), q, log_)) {
            if (q.fkt == kStateWord) term_.stateAsked(now);
            sink_.send(q);
        }
        // only where no command on type 0 was ever carried out: a cluster that works is not moved to another type
        if (!cluster_.slow && !term_.acks() && (term_.notNow() || (term_.noStateWord() && !rec_.fastWorks() && !knownFast()))) {
            log_.line(term_.notNow() ? "the cluster refuses our commands on transmission type 0 (error 41): on type 4 from here on"
                                     : "the cluster has no state word (FFFF): on transmission type 4 from here on");
            rec_.setSlow();
        }
        otherFields();
        if (looksOther()) return kWhyAsking;             // nothing more into fields it refuses, until area 15 has spoken
        Cluster c;
        assumed_ = rec_.usable(now, c);
        if (!assumed_) return rec_.gaveUp() ? kWhyUnknown : kWhyAsking;
        if (!c.sameAs(cluster_)) {
            if (shown_) hide(now);                       // with the fields it was drawn with
            cluster_ = c; saveTried_ = false;
            drawn_ = 0; redraw_ = false; gearRefused_ = dialRefused_ = sportRefused_ = false;
            useLayout();
        }
        if (!keep(c)) return kWhyNotSaved;
        int w = kPlaneW, h = kPlaneH;
        rec_.planeSize(w, h);
        if (w != planeW_ || h != planeH_ || rec_.planePair() != planePair_) {
            if (drawn_ && cluster_.type == k6wb) hide(now);  // the texts and the bar do not stand in these areas
            planeW_ = w; planeH_ = h; planePair_ = rec_.planePair();
        }
        if (!hasHud(c.type)) return kWhyNoHud;
        return cluster_.guidanceMoves() ? guidancePlace(now) : 0;
    }
    // A 6WA-extended shows our fields where it shows the guidance: in its HUD or in the cluster itself. nbt-hud draws for the HUD,
    // so nothing is sent while the guidance is in the cluster or its place is not known
    const char* guidancePlace(long long now) {
        if (term_.moves() != moves_) {
            moves_ = term_.moves();
            if (term_.place() == 0 && shown_) againMs_ = now + kMovedMs;
            rec_.wantState();                                // not every cluster tells the word by itself
        }
        const int place = term_.place();
        // whether the F15 made for China has such a word is not known: without one it is drawn, as a 6WA-full is
        if (place < 0) return cluster_.type == k6waExtended ? kWhyAsking : 0;
        if (place == 1) {
            if (shown_) {                                    // it went there while, perhaps because, we drew
                holdMs_ = !holdMs_ || now - shownAt_ > 2 * kHoldMaxMs ? int(kHoldMs) : holdMs_ * 2 > kHoldMaxMs ? int(kHoldMaxMs) : holdMs_ * 2;
                holdUntil_ = now + holdMs_;
            }
            return kWhyInCluster;
        }
        if (now < holdUntil_) return kWhyInCluster;
        // what was drawn before stays at the other place (an F82): all of it again, once it has settled
        if (againMs_ >= 0 && now >= againMs_ && (movedMs_ < 0 || now - movedMs_ >= kMovedRestMs)) {
            againMs_ = -1; movedMs_ = now;
            if (shown_) hide(now, true);
        }
        return 0;
    }
    // the type on flash, only when it is another one than there. Another kind is written before it is drawn: its proofs must
    // not be taken for this one's after a restart
    // a cluster that an earlier start found to take type 0: the missing state word alone says nothing against it, only error 41 does
    bool knownFast() const { return stored_.type != kClusterUnknown && !stored_.slow; }
    bool keep(const Cluster& c) {
        const bool other = !c.sameAs(stored_.type == kClusterUnknown ? Cluster(k6waFull) : stored_);
        if (!other && !(rec_.settled() && (stored_.type == kClusterUnknown || (c.wide && !stored_.wide)))) return true;
        if (!saveTried_) {
            saveTried_ = true;
            if (!store_ || store_->save(c, other)) {
                stored_ = c; saveTried_ = false;
                log_.line(("cluster's type kept for the next start: " + std::string(clusterKey(c.type))).c_str());
                return true;
            }
            log_.line("the cluster's type could not be written to flash");
        }
        return !other;
    }
    // A 2014 F15 made for China has the 6WA-full's function list and refuses its fields: 10, 0D and 13, but not the frame 01.
    // Never once one of the three was taken: a 6WA-full can lose its areas for a while, and its area 03 is something else
    bool looksOther() const {
        return recognises_ && cluster_.type == k6waFull && rec_.known() && rec_.cluster().type == k6waFull && !rec_.cluster().wide && term_.tookArea(kF15.area) &&
               !term_.tookArea(kF15.dist) && !term_.tookArea(kF15.unit) && !term_.tookArea(kF15.bar) &&
               term_.refusedArea(kF15.dist) >= 3 && term_.refusedArea(kF15.unit) >= 3 && term_.refusedArea(kF15.bar) >= 1;
    }
    // ... and never where area 15 proved the layout, in this start or an earlier one: asked twice first, 10 s apart
    void otherFields() {
        if (!looksOther() || rec_.tries15() < 2) return;
        log_.line("the cluster refuses the 6WA-full's number, unit and bar: the 6WA-extended's fields from here on, the bar on 0B");
        rec_.setOther();
    }
    void enter(State s, const char* why, long long now) {
        if (s == state_ && !strcmp(why, why_)) return;
        if (s == kDrawing) { drawingSince_ = now; answer_ = kAwaited; }
        state_ = s; why_ = why;
        char line[96];
        snprintf(line, sizeof line, "%s: %s", s == kDrawing ? "HUD" : s == kAside ? "HUD aside" : s == kListening ? "HUD off" : "end",
                 why);
        log_.line(line);
    }
    // it goes on drawing without an answer: the HUD may show it all the same
    void checkAnswer(long long now) {
        const long long ack = term_.lastAckMs();
        const int wait = cluster_.slow ? int(kSlowAnswerMs) : int(kAnswerMs);
        const Answer a = ack >= drawingSince_ && now - ack <= wait ? kAnswered :
                         now - (ack > drawingSince_ ? ack : drawingSince_) > wait ? kNoAnswer : kAwaited;
        if (a == answer_) return;
        if (a == kNoAnswer) log_.line("the cluster has not answered our commands for 5 s: the HUD may show nothing");
        else if (a == kAnswered) log_.line("the cluster answers our commands");
        answer_ = a;
        // the car just started and the cluster woke up after us: what the 3 s refresh does not repeat goes out once more
        if (a == kAnswered && ack - shownAt_ > (cluster_.slow ? int(kSlowLateMs) : int(kLateMs))) {
            const uint16_t k = term_.kombi();
            number(l_->unit, "rpm", now);
            if (guidanceOn_) send(guidance(k, true), now);
            shownStreet_.clear(); redraw_ = drawn_ != 0; lastRefresh_ = now - kRefreshMs;
        }
    }
    // refused 5 times in a row and never yet confirmed: right after the car's start the cluster may not be ready. Once it
    // confirmed anything, or after the last try, a refusal stands until the HUD rpm is switched on again
    void tryAgain(long long now) {
        if (!term_.refused() || term_.lastAckMs() >= 0 || again_ >= int(kAgainMax)) return;
        if (refusedMs_ < 0) { refusedMs_ = now; return; }
        if (now - refusedMs_ < kAgainMs) return;
        refusedMs_ = -1; ++again_;
        term_.forgetRefusals();
        char line[64]; snprintf(line, sizeof line, "refused so far: tried again (%d of %d)", again_, int(kAgainMax)); log_.line(line);
    }
    void send(const Out& m, long long now, int test = -1) {
        if (m.fblock != kTerminal) { sink_.send(m); return; }
        Out to = m;
        if (test < 0) to.inst = l_->inst;
        if (cluster_.slow && !to.tx) to.tx = 4;
        sink_.send(to);
        term_.sent(to, now, test);
    }
    // a number or its unit, and the line above them, in the coding this cluster takes. Those that want transmission type 4
    // show boxes for Latin-1 letters (nbt_cluster)
    void number(unsigned area, const std::string& text, long long now) {
        const uint16_t k = term_.kombi();
        if (l_->bothCodings || cluster_.slow) send(textUtf16(k, area, text), now);
        if (!cluster_.slow) send(textLatin1(k, area, text), now);
    }
    void line(const std::string& text, long long now) {
        const uint16_t k = term_.kombi();
        send(l_->bothCodings || cluster_.slow ? textUtf16(k, l_->street, text) : textLatin1(k, l_->street, text), now);
    }
    void subs(bool on, long long now) {
        if (!l_->subCount) send(visible(term_.kombi(), l_->bar, on && !barHidden_), now);
        for (size_t i = 0; i < l_->subCount; ++i)
            send(visible(term_.kombi(), l_->subs[i], on && !(barHidden_ && l_->subs[i] == l_->bar) &&
                         !(frameSwapped_ && (l_->subs[i] == kJunctionUnit || l_->subs[i] == kJunctionBar))), now);   // frame 3's own
    }
    // the fields we use made visible, the arrow pair emptied (a ghost of the last turn must not stand beside the rpm)
    void show(long long now) {
        const uint16_t k = term_.kombi();
        barHidden_ = false; planeShown_ = 0;
        if (l_->guidance) { send(guidance(k, true), now); guidanceOn_ = true; }   // before the fields, as nbt_cluster
        if (cluster_.type == k6wb) {
            // what BMW last drew is off: the top line's picture (its "ghost arrow"), the small symbol, its near arrow and the lanes
            static const unsigned theirs[] = {0x18, 0x19, 0x1D, 0x1E, 0x20, 0x21, 0x22, 0x23, 0x24, 0x1F};
            for (size_t i = 0; i < sizeof theirs / sizeof *theirs; ++i) send(visible(k, theirs[i], false), now);
        }
        send(clear(k, l_->drawA), now); send(clear(k, l_->drawB), now);
        line("", now);
        const bool frameLast = cluster_.type == k6wb;         // BMW shows it once the rest is in
        if (!frameLast) send(visible(k, l_->area, true), now);
        send(visible(k, l_->dist, true), now);
        send(visible(k, l_->unit, true), now);
        send(visible(k, l_->street, true), now);
        shownStreet_.clear();
        if (!cluster_.startsTried()) send(barRange(k, l_->bar), now);
        subs(true, now);
        number(l_->unit, "rpm", now);
        if (frameLast) { send(guidingStep(k, l_->area, 2), now); send(visible(k, l_->area, true), now); }
        if (o_.guidanceActive && !guidanceOn_) { send(guidance(k, true), now); guidanceOn_ = true; }
        shown_ = true; shownRpm_.clear(); shownBar_ = -1; lastRefresh_ = now; lastDraw_ = -1;
        routeText_ = false; drawn_ = 0; shownAt_ = now; sportTextHidden_ = false;
        for (int i = 0; i < kTestCount; ++i) { test_[i].asked = test_[i].drawn = test_[i].summed = false; }
        scanNext_ = 0; scanHudSent_ = false; frame3PrepMs_ = -1;
    }
    void send2(const Out& a, const Out& b, long long now, int test = -1) { send(a, now, test); send(b, now, test); }
    int wideOwner() const {
        for (int i = 0; i < kTestCount; ++i) if (testUsesWide(i) && test_[i].drawn) return i;
        return -1;
    }
    // area test 2 taken back, in its wait as well: the swap only if it was sent, as a second one would swap the frames
    // again. Frame 1 is always shown: the arrows of whoever draws now stand in it. hide() hides it after this
    void restoreFrames(long long now) {
        const uint16_t k = term_.kombi();
        if (frameSwapped_) send(swap(k, kFrame3, kFrame1, true), now, kTestFrame3);
        send2(clear(k, kWideA), clear(k, kWideB), now, kTestFrame3);
        send2(visible(k, kWideA, false), visible(k, kWideB, false), now, kTestFrame3);
        send(visible(k, kFrame3, false), now, kTestFrame3);
        send(visible(k, kFrame1, true), now, kTestFrame3);
        frameSwapped_ = false; frame3PrepMs_ = -1; wideHiddenMs_ = now; undoWaits_ = true;
    }
    void eraseTest(int i, long long now, bool restoreFields) {
        const uint16_t k = term_.kombi();
        if (!test_[i].drawn && i != kTestScan) {
            // only the size was asked: nothing of ours is in the HUD
        } else if (i == kTestFrame1) {
            send2(clear(k, kWideA), clear(k, kWideB), now, i);
            send2(visible(k, kWideA, false), visible(k, kWideB, false), now, i);
            wideHiddenMs_ = now; undoWaits_ = true;
        } else if (i == kTestFrame3 && framesToRestore()) {
            restoreFrames(now);
            if (restoreFields) {
                subs(true, now);
                shownRpm_.clear(); shownBar_ = -1;
            }
        } else if (i == kTestScan) {
            scanNext_ = 0; scanHudSent_ = false;
        }
        test_[i].asked = test_[i].drawn = test_[i].summed = false;
    }
    void eraseTests(long long now, bool restoreFields) {
        for (int i = 0; i < kTestCount; ++i) if (test_[i].drawn || test_[i].asked) eraseTest(i, now, restoreFields);
    }
    // test 1: 286 x 150 picture in 15 and 16 on Frame 1 (PR 462 method)
    void sendFrame1Picture(int w, int h, bool known, long long now) {
        const uint16_t k = term_.kombi();
        Test& s = test_[kTestFrame1];
        s.drawn = true; s.summed = false; s.ms = now;
        char line[160];
        const std::vector<uint8_t> packed = w <= 400 && h <= 300 ? packPicture(testPicture(w, h, 1)) : std::vector<uint8_t>();
        if (packed.empty() || packed.size() > size_t(kPictureMax)) {
            snprintf(line, sizeof line, "area test 1: no picture sent, %d x %d is too large for one", w, h);
            log_.line(line);
            return;
        }
        send2(clear(k, kWideA), clear(k, kWideB), now, kTestFrame1);
        send(picture(k, kWideA, 1, packed), now, kTestFrame1);
        send(picture(k, kWideB, 1, packed), now, kTestFrame1);
        send2(visible(k, kWideA, true), visible(k, kWideB, true), now, kTestFrame1);
        snprintf(line, sizeof line, "area test 1: a picture of %d x %d (%s), %u bytes, sent into 15 and 16 (frame 1)", w, h,
                 known ? "the cluster's size" : "a guess, no size heard", unsigned(packed.size()));
        log_.line(line);
    }
    // test 2 phase A: PR 462 Frame 3 overlay setup — hide Frame 1/2/3, 0x0F/0x12/0x14, 0x15/0x16, send C05 on tx 3,
    // then wait kFrame3WaitMs (~1 s) before phase B swaps 16->15, 01->03 and re-shows Frame 1 underneath
    void sendFrame3Picture(int w, int h, bool known, long long now) {
        const uint16_t k = term_.kombi();
        Test& s = test_[kTestFrame3];
        s.drawn = true; s.summed = false; s.ms = now;
        char line[160];
        const std::vector<uint8_t> packed = w <= 400 && h <= 300 ? packPicture(testPicture(w, h, 2)) : std::vector<uint8_t>();
        if (packed.empty() || packed.size() > size_t(kPictureMax)) {
            snprintf(line, sizeof line, "area test 2: no picture sent, %d x %d is too large for one", w, h);
            log_.line(line);
            return;
        }
        send(visible(k, kFrame1, false), now, kTestFrame3);
        send(visible(k, kFrame2, false), now, kTestFrame3);
        send(visible(k, kFrame3, false), now, kTestFrame3);
        send2(visible(k, kWideA, false), visible(k, kWideB, false), now, kTestFrame3);
        send(visible(k, kJunctionUnit, false), now, kTestFrame3);
        send(visible(k, kJunctionDist, false), now, kTestFrame3);
        send(visible(k, kJunctionBar, false), now, kTestFrame3);
        send(visible(k, kWideB, true), now, kTestFrame3);
        send(clear(k, kWideA), now, kTestFrame3);
        send(picture(k, kWideA, 1, packed, 0, 0, kFormatRaw, 3), now, kTestFrame3);
        frame3PrepMs_ = now;
        snprintf(line, sizeof line, "area test 2: a picture of %d x %d (%s), %u bytes, sent into 15 on tx 3 (waiting 1 s for frame 3)",
                 w, h, known ? "the cluster's size" : "a guess, no size heard", unsigned(packed.size()));
        log_.line(line);
    }
    // test 2 phase B: after ~1 s with both frames off, swap 16->15, swap 01->03, and re-show Frame 1 underneath
    void finishFrame3Swap(long long now) {
        const uint16_t k = term_.kombi();
        send(swap(k, kWideB, kWideA, true), now, kTestFrame3);
        send(swap(k, kFrame1, kFrame3, true), now, kTestFrame3);
        send(visible(k, kFrame1, true), now, kTestFrame3);
        frameSwapped_ = undoWaits_ = true;
        frame3PrepMs_ = -1;
        test_[kTestFrame3].ms = now;
    }
    // test 3: read-only C04 sweep across 0x01..0x3F on 82/00 plus 0x15 on 82/02
    bool scanStep(long long now) {
        Test& s = test_[kTestScan];
        if (!s.on) {
            if (s.asked || s.drawn) eraseTest(kTestScan, now, false);
            return false;
        }
        if (term_.othersDrewOnceSince(now - kNoticeMs)) return false;
        const uint16_t k = term_.kombi();
        if (!s.asked) {
            term_.resetScan();
            s.asked = true; s.drawn = false; s.summed = false; s.ms = now;
            scanNext_ = kScanFirst; scanHudSent_ = false;
            log_.line("area test 3: scanning 82/00 handles 01..3F and 82/02 (read-only C04)");
        }
        if (scanNext_ <= unsigned(kScanLast)) {
            for (int n = 0; n < int(kScanBatch) && scanNext_ <= unsigned(kScanLast); ++n, ++scanNext_)
                send(askSize(k, scanNext_, 0), now, kTestScan);
            s.ms = now;
            return true;
        }
        if (!scanHudSent_) {
            send(askSize(k, kWideA, kScanHudInst), now, kTestScan);
            scanHudSent_ = true; s.drawn = true; s.ms = now;
            return true;
        }
        if (!s.summed && now - s.ms >= kTestSumMs) {
            s.summed = true;
            term_.logScanSummary(log_);
        }
        return false;
    }
    // one step of the area tests, with the send queue empty. True when something was sent
    bool testStep(long long now) {
        // untick cleanups first so switching between wide tests frees 15/16 right away
        if (cluster_.type != k6waFull) return false;          // areas of the 6WA-full, something else on the others
        for (int i = 0; i < kTestCount; ++i) {
            if (!test_[i].on && test_[i].drawn) { eraseTest(i, now, true); return true; }
            if (!test_[i].on) test_[i].asked = false;
        }
        if (frame3PrepMs_ >= 0) {
            // somebody just drew: a route may have begun, frame 1 is theirs. The test starts again once it is quiet
            if (term_.othersDrewOnceSince(now - kNoticeMs)) { eraseTest(kTestFrame3, now, false); return true; }
            if (now - frame3PrepMs_ >= kFrame3WaitMs) { finishFrame3Swap(now); return true; }
            return false;
        }
        if (scanStep(now)) return true;
        for (int i = 0; i < 2; ++i) {
            Test& s = test_[i];
            if (!s.on) continue;
            if (term_.othersDrewOnceSince(now - kNoticeMs)) continue;
            const int owner = wideOwner();
            if (owner >= 0 && owner != i) continue;
            if (!s.drawn && wideHiddenMs_ >= 0 && now - wideHiddenMs_ < kRestMs) continue;
            const uint16_t k = term_.kombi();
            if (!s.asked) {
                term_.forgetTest(i);
                send2(askSize(k, kWideA), askSize(k, kWideB), now, i);
                s.asked = true; s.ms = now;
                return true;
            }
            int w = kWideW, h = kWideH;
            const bool known = term_.wideSize(w, h);
            if (!s.drawn) {
                if (!known && now - s.ms < kSizeMs) continue;
                if (i == kTestFrame1) sendFrame1Picture(w, h, known, now);
                else sendFrame3Picture(w, h, known, now);
                return true;
            }
            if (!s.summed && now - s.ms >= kPictureSumMs) {
                s.summed = true;
                char line[120];
                snprintf(line, sizeof line, "area test %d: %u commands confirmed, %u refused", i + 1, term_.testAcks(i), term_.testErrors(i));
                log_.line(line);
            }
        }
        return false;
    }
    void heardGear(int number) {
        if (number == gearSeen_) return;
        gearSeen_ = number; gear_ = gearLetter(number);
        char line[80];
        snprintf(line, sizeof line, "gear %c (driving.gear %d) at %d rpm", gear_ ? gear_ : '?', number, feed_.rpm());
        log_.line(line);
    }
    // D, S or M stands with a forward gear only
    void heardLetter(bool on, char letter) {
        leverOn_ = on;
        letter = on && gear_ >= '1' && gear_ <= '8' ? letter : 0;
        if (letter == letter_) return;
        letter_ = letter;
        char line[64];
        snprintf(line, sizeof line, "lever %c (gear %c) at %d rpm", letter ? letter : '?', gear_ ? gear_ : '?', feed_.rpm());
        log_.line(line);
    }
    int letterKey() const { return letter_ == 'D' ? 1 : letter_ == 'S' ? 2 : letter_ == 'M' ? 3 : 0; }
    void heardMode(int mode) {
        if (mode == modeSeen_) return;
        modeSeen_ = mode;
        const char* const label = driveModeLabel(mode);
        driveMode_ = label ? mode : 0;
        char line[80];
        if (label) snprintf(line, sizeof line, "driving mode %s (driving.mode %d)", label, mode);
        else snprintf(line, sizeof line, "driving mode ? (driving.mode %d)", mode);
        log_.line(line);
    }
    // the bar and the shapes ask for a confirmation: chosen in Diagnostics, or the cluster takes them only so.
    // A change sends both once more: what went out the other way may never have been drawn
    void chooseForm() {
        const bool now = o_.barAck || term_.startsRefused() || !cluster_.startsTried();
        if (now == confirmed_) return;
        confirmed_ = now; shownBar_ = -1; redraw_ = drawn_ != 0;
        if (now) term_.confirmationAsked();
    }
    // design B, without flicker: into the hidden area 04, swapped in, then the same into 05 and swapped back. It always
    // ends in 05 with 04 empty: nbt_cluster draws a route's first arrow into 04 without emptying it, swaps, and empties 05,
    // so nothing of the gear stays beside the arrow. Without confirmation where the cluster takes that, as the bar:
    // nbt_cluster takes confirmed drawings for the iDrive navigation
    void drawGear(long long now) {
        drawInArrow(largeShapes(gear_, letter_), wantedGear(), confirmed_, now);
    }
    void drawInArrow(const std::vector<Shape>& shapes, int key, bool ack, long long now) {
        const uint16_t k = term_.kombi();
        const Fit f = fit();
        if (cluster_.type == k6wb) { drawPlane(shapes, now); drawn_ = key; redraw_ = false; return; }
        for (int pass = 0; pass < 2; ++pass) {
            const unsigned to = pass ? l_->drawB : l_->drawA, from = pass ? l_->drawA : l_->drawB;
            send(clear(k, to), now);
            send(style(k, 0x219, to, 0), now); send(style(k, 0x21B, to, 4), now);   // no line, BMW's white
            for (size_t i = 0; i < shapes.size(); ++i) send(polygon(k, to, unsigned(i), fitted(shapes[i], f), ack), now);
            send(swap(k, from, to, ack), now);
        }
        send(clear(k, l_->drawA), now);
        if (!drawn_) send(visible(k, l_->drawB, true), now);   // at once, not with the next refresh
        drawn_ = key; redraw_ = false;
    }
    Fit fit() const { return fitFor(cluster_.type, planeW_, planeH_, o_.gear != 'D'); }
    // A 6WB's HUD shows every shape as it comes, so they go into an area that is not seen: 20 while 1F is, and the other way
    // round. Where 20 is not as large as 1F, into 1F hidden meanwhile. A phone's route shows 1F itself and hides 20 (nbt_cluster)
    void drawPlane(const std::vector<Shape>& shapes, long long now) {
        const uint16_t k = term_.kombi();
        const Fit f = fit();
        const unsigned to = planePair_ && planeShown_ == l_->drawA ? l_->drawB : l_->drawA, was = planeShown_;
        if (was == to) send(visible(k, to, false), now);
        send(clear(k, to), now);
        send(style(k, 0x219, to, 0), now); send(style(k, 0x21B, to, 4), now);
        for (size_t i = 0; i < shapes.size(); ++i) send(polygon(k, to, unsigned(i), fitted(shapes[i], f), true), now);
        send(visible(k, to, true), now);
        if (was && was != to) send(visible(k, was, false), now);
        planeShown_ = to;
    }
    // design C, the same way: first what is seen, then the other area. The colour and "no line" stay with an area over a
    // clear (nbt_cluster sends them when they change), so they go out with the first drawing only
    void drawDial(int key, long long now) {
        const uint16_t k = term_.kombi();
        const std::vector<Shape> shapes = dialShapes(lit_, gear_, letter_);
        const Fit f = fit();
        if (cluster_.type == k6wb) { drawPlane(shapes, now); drawn_ = key; dialMs_ = now; redraw_ = false; return; }
        for (int pass = 0; pass < 2; ++pass) {
            const unsigned to = pass ? l_->drawB : l_->drawA, from = pass ? l_->drawA : l_->drawB;
            send(clear(k, to), now);
            if (drawn_ < kDialKey || drawn_ >= kSportKey || redraw_) { send(style(k, 0x219, to, 0), now); send(style(k, 0x21B, to, 4), now); }
            for (size_t i = 0; i < shapes.size(); ++i) send(polygon(k, to, unsigned(i), fitted(shapes[i], f), confirmed_), now);
            send(swap(k, from, to, confirmed_), now);
        }
        send(clear(k, l_->drawA), now);
        if (!drawn_) send(visible(k, l_->drawB, true), now);
        drawn_ = key; dialMs_ = now; redraw_ = false;
    }
    // design D (Sport): M-style curved rev band, scale numbers, large gear, divider and live driving mode in 04 / 05.
    // Always ends in 05 with 04 cleared (as drawGear/drawDial), so a phone route's first arrow into 04 never overlaps Sport.
    void drawSport(int key, long long now) {
        const uint16_t k = term_.kombi();
        // only the colour 04 is known on every cluster (white, orange at night)
        const std::vector<ColouredShape> shapes = sportShapes(lit_, o_.maxRpm, gear_, driveMode_, cluster_.type != k6waFull, letter_);
        const Fit f = fit();
        if (cluster_.type == k6wb) {
            std::vector<Shape> plain;
            for (size_t i = 0; i < shapes.size(); ++i) plain.push_back(shapes[i].shape);
            drawPlane(plain, now); drawn_ = key; dialMs_ = now; redraw_ = false;
            return;
        }
        for (int pass = 0; pass < 2; ++pass) {
            const unsigned to = pass ? l_->drawB : l_->drawA, from = pass ? l_->drawA : l_->drawB;
            send(clear(k, to), now);
            send(style(k, 0x219, to, 0), now);
            int curColour = -1;
            for (size_t i = 0; i < shapes.size(); ++i) {
                if (int(shapes[i].colour) != curColour) {
                    curColour = shapes[i].colour;
                    send(style(k, 0x21B, to, shapes[i].colour), now);
                }
                send(polygon(k, to, unsigned(i), fitted(shapes[i].shape, f), confirmed_), now);
            }
            send(swap(k, from, to, confirmed_), now);
        }
        send(clear(k, l_->drawA), now);
        if (!drawn_) send(visible(k, l_->drawB, true), now);
        drawn_ = key; dialMs_ = now; redraw_ = false;
    }
    // BMW's bar makes room for the dial and Sport, and comes back whenever neither is there
    void hideBar(bool hidden, long long now) {
        if (hidden == barHidden_) return;
        barHidden_ = hidden; shownBar_ = -1;
        send(visible(term_.kombi(), l_->bar, !hidden), now);
    }
    // Sport empties the rpm/unit texts so the whole 207 x 152 area is clear; restored when leaving Sport
    void hideSportText(bool hidden, long long now) {
        if (hidden == sportTextHidden_) return;
        sportTextHidden_ = hidden;
        if (hidden) {
            number(l_->dist, "", now);
            number(l_->unit, "", now);
            shownRpm_.clear();
        } else {
            number(l_->unit, "rpm", now);
            shownRpm_.clear();
        }
    }
    int wantedGear() const { return gear_ ? letterKey() * 256 + gear_ : 0; }
    // the drawing wanted now: 0 none, a gear's letter (B), the dial (C), or Sport (D)
    int wanted() {
        if (fit().percent < kFitLeast) return 0;                // a drawing area too small for any of it
        if (o_.gear == 'B') return wantedGear();
        if (o_.gear != 'C' && o_.gear != 'D') return 0;
        const bool sport = o_.gear == 'D';
        bool& refused = sport ? sportRefused_ : dialRefused_;
        const bool sameMode = sport ? drawn_ >= kSportKey : (drawn_ >= kDialKey && drawn_ < kSportKey);
        if (redraw_) errorsBefore_ = term_.shapeErrors();       // those were for the other form
        if (!sameMode) { lit_ = -1; errorsBefore_ = term_.shapeErrors(); }
        else if (!refused && term_.shapeErrors() - errorsBefore_ >= unsigned(kDialErrors)) {
            refused = true;
            log_.line(sport ? "the cluster refuses Sport's shapes: the bar again until the HUD rpm is switched on again"
                            : "the cluster refuses the dial's shapes: the bar again until the HUD rpm is switched on again");
        }
        if (refused) return 0;
        lit_ = sport ? sportLit(feed_.rpm(), o_.maxRpm, lit_) : dialLit(feed_.rpm(), o_.maxRpm, lit_);
        return (sport ? int(kSportKey) + (driveMode_ & 0xF) * 8192 : int(kDialKey)) + letterKey() * 0x20000 + lit_ * 256 + gear_;
    }
    // not in one burst with the fields, and not when somebody just drew: a route may have begun, and its first arrow is
    // drawn only once
    bool mayDrawGear(long long now) {
        const bool dial = o_.gear == 'C', sport = o_.gear == 'D';
        bool& refused = sport ? sportRefused_ : dial ? dialRefused_ : gearRefused_;
        DrawGuard* const guard = sport ? sportGuard_ : dial ? dialGuard_ : gearGuard_;
        if (now - shownAt_ < kGearAfterMs || term_.othersDrewOnceSince(now - kNoticeMs)) return false;
        if (refused) return false;
        if (!guard || guard->open()) return true;
        refused = true;
        log_.line(sport ? "draw guard: sport-attempt could not be written, no Sport until the HUD rpm is switched on again"
                : dial ? "draw guard: dial-attempt could not be written, no rpm dial until the HUD rpm is switched on again"
                       : "draw guard: gear-attempt could not be written, no drawn gear until the HUD rpm is switched on again");
        return false;
    }
    // a phone's route begins while the dial or Sport is still going out, which takes up to a second: what is left of it would
    // wipe the first arrow, so it is given up. It can be cut off anywhere, before or after a swap: 05 is shown and 04 hidden
    // by name, both emptied, as the arrow expects them. Not when somebody has drawn already: that may be the arrow. And not while area test
    // 2's swap or the clearing up of a test may still wait: dropped, it would never be done
    void cutRedraw(long long now) {
        if (state_ != kDrawing || drawn_ < kDialKey || undoWaits_ || !sink_.waiting()) return;
        term_.neverSent(sink_.drop());
        drawn_ = 0; redraw_ = false;
        if (term_.othersDrewOnceSince(now - kNoticeMs)) return;
        const uint16_t k = term_.kombi();
        send(visible(k, l_->drawA, false), now); send(visible(k, l_->drawB, cluster_.type != k6wb), now);
        planeShown_ = 0;
        send(clear(k, l_->drawA), now); send(clear(k, l_->drawB), now);
    }
    void eraseGear(long long now) {
        if (!drawn_) return;
        if (planeShown_) send(visible(term_.kombi(), planeShown_, false), now);
        planeShown_ = 0;
        send(clear(term_.kombi(), l_->drawA), now); send(clear(term_.kombi(), l_->drawB), now);
        drawn_ = 0; redraw_ = false;
    }
    // "Route start" on the street line in place of the rpm, only while nbt_cluster surely waits: it sends a street once,
    // ours written after it would stay. Otherwise its arrows come at once. Texts only: a bar makes it wait longer
    void routeStart(long long now) {
        if (!term_.arrowsWait(now) || term_.othersDraw(now) || term_.othersDrewOnceSince(now - kNoticeMs)) return;
        line("Route start", now);
        number(l_->unit, "", now);
        number(l_->dist, "", now);
        eraseGear(now);
        routeText_ = true;
        log_.line("HUD: Route start");
    }
    // someone drew into our fields since the phone's route began
    bool othersTook() const { return quietSince_ >= 0 && term_.othersDrewSince(quietSince_ - kNoticeMs); }
    void leave(long long now) {
        if (othersTook()) letGo(now);
        else hide(now);
    }
    // the fields are someone else's now: nothing drawn or hidden, a hide would take their arrows away
    void letGo(long long now) {
        if (guidanceOn_) log_.line("route guidance active stays: someone else draws");
        guidanceOn_ = false; shown_ = false; routeText_ = false; drawn_ = 0; redraw_ = false;
        eraseTests(now, false);
        // a 6WB: what stands in 20 would stay beside their arrow in 1F. If 1F is the one seen, it is theirs already
        if (cluster_.type == k6wb && planeShown_ == l_->drawB) {
            send(visible(term_.kombi(), l_->drawB, false), now); send(clear(term_.kombi(), l_->drawB), now);
        }
        planeShown_ = 0;
        hideBar(false, now);                        // their bar, which we had hidden for the dial; draws nothing
        log_.line("HUD fields left to who draws now");
    }
    // as nbt_cluster's hide6wa: texts emptied, our fields hidden, the container last
    // again: shown anew at once, so the guidance stays active
    void hide(long long now, bool again = false) {
        const uint16_t k = term_.kombi();
        chooseForm();                                // update() may not have come to it: a 6WB refused this bar (error 04)
        if (cluster_.type == k6wb) send(visible(k, l_->area, false), now);   // as BMW's controller: the frame first
        number(l_->dist, "", now);
        number(l_->unit, "", now);
        if (routeText_ || !shownStreet_.empty()) { line("", now); routeText_ = false; }
        eraseGear(now);
        eraseTests(now, false);
        send(bar(k, l_->bar, 0, confirmed_), now);
        send(visible(k, l_->street, false), now);
        subs(false, now);
        barHidden_ = false;
        send(visible(k, l_->dist, false), now);
        send(visible(k, l_->unit, false), now);
        if (cluster_.type != k6wb) send(visible(k, l_->area, false), now);
        if (guidanceOn_ && !again) {
            // our 00 would close the HUD on the iDrive navigation's arrows while its own route still runs
            if (term_.othersDrewLately(now)) log_.line("route guidance active stays: the iDrive navigation drew lately");
            else send(guidance(k, false), now);
            guidanceOn_ = false;
        }
        shown_ = false;
        log_.line("HUD fields hidden");
    }
    void update(long long now) {
        if (lastDraw_ >= 0 && now - lastDraw_ < (cluster_.slow ? int(kSlowEveryMs) : int(kEveryMs))) return;
        // nothing new until everything before it went out: on a slow bus the HUD gets the newest rpm less often, instead
        // of a queue of old ones that fills up
        if (sink_.waiting()) return;
        undoWaits_ = false;
        const uint16_t k = term_.kombi();
        chooseForm();
        if (testStep(now)) { lastDraw_ = now; return; }
        if (frame3PrepMs_ >= 0) return;   // keep both frames off during the 1 s pre-swap pause
        if (now - lastRefresh_ >= kRefreshMs) {     // after a Check Control message the cluster may have hidden them
            send(visible(k, l_->area, true), now);
            send(visible(k, l_->dist, true), now);
            send(visible(k, l_->unit, true), now);
            if (!shownStreet_.empty()) send(visible(k, l_->street, true), now);
            subs(true, now);
            if (drawn_) send(visible(k, cluster_.type == k6wb ? planeShown_ : l_->drawB, true), now);
            if (test_[kTestFrame1].drawn) send2(visible(k, kWideA, true), visible(k, kWideB, true), now, kTestFrame1);
            if (frameSwapped_) send2(visible(k, kFrame3, true), visible(k, kWideA, true), now, kTestFrame3);   // over frame 1
            shownRpm_.clear(); shownBar_ = -1;
            lastRefresh_ = now;
        }
        // design A: the gear on the street line, above the rpm. The unit field beside the number has room for three digits
        // only (F15, 2026-12-28), so the rpm cannot go there. Not over a street somebody may just have written
        // The driving mode stands on the same line in A, B and C: it is the HUD's top line of about 22 columns, which BMW shows
        // together with its arrow, so it is clear of what B and C draw there. Sport draws the mode itself, unless it is refused
        std::string street;
        if (o_.gear == 'A' && gear_) {
            // without the lever's word a D stands for "a forward gear", as before; with it only what the gearbox said
            if (gear_ >= '1' && gear_ <= '8' && (letter_ || !leverOn_)) street = letter_ ? letter_ : 'D';
            street += gear_;
        }
        const char* const mode = o_.gear && (o_.gear != 'D' || sportRefused_) ? driveModeLabel(driveMode_) : 0;
        if (mode) { if (!street.empty()) street += ' '; street += mode; }
        const std::string text = rpmText(feed_.rpm());
        const int value = barValue(feed_.rpm(), o_.maxRpm);
        bool any = false;
        if (!sportTextHidden_ && text != shownRpm_) {
            number(l_->dist, text, now);
            shownRpm_ = text; any = true;
        }
        if (street != shownStreet_ && !term_.othersDrewOnceSince(now - kNoticeMs)) {
            line(street, now);
            if (shownStreet_.empty()) send(visible(k, l_->street, true), now);    // the refresh leaves an empty line out
            shownStreet_ = street; any = true;
        }
        if (!barHidden_ && value != shownBar_) {
            send(bar(k, l_->bar, value, confirmed_), now);
            shownBar_ = value; any = true;
        }
        const int want = wanted();
        const bool sport = want >= kSportKey;
        const bool dial = want >= kDialKey && want < kSportKey;
        const bool ready = !(dial || sport) || dialMs_ < 0 || now - dialMs_ >= (cluster_.slow ? int(kSlowDialEveryMs) : int(kDialEveryMs));
        if ((want != drawn_ || redraw_) && ready && (!want || mayDrawGear(now))) {
            if (sport) drawSport(want, now); else if (dial) drawDial(want, now); else if (want) drawGear(now); else eraseGear(now);
            any = true;
        }
        hideBar(drawn_ >= kDialKey, now);
        hideSportText(drawn_ >= kSportKey, now);
        if (any) lastDraw_ = now;
    }
    // --get-rpm: once the link has been up 30 s without EngineSpeed2, a read-only Get to whoever sends the block,
    // at most three, 20 s apart
    void maybeGet(const World& w, long long now) {
        if (!o_.getRpm || !w.linkUp || w.hmiDown || feed_.rpmCount() || gets_ >= kGetMax || linkSince_ < 0) return;
        if (now - linkSince_ < kGetAfterMs || (lastGet_ >= 0 && now - lastGet_ < kGetEveryMs)) return;
        const uint16_t to = feed_.sender();
        lastGet_ = now; ++gets_;
        if (!to) { log_.line("no EngineSpeed2 and nobody sends 05/00: nothing to ask"); gets_ = kGetMax; return; }
        send(getEngineSpeed(to), now);
        char line[96];
        snprintf(line, sizeof line, "asked %04X for EngineSpeed2 (read-only Get %d of %d)", to, gets_, int(kGetMax));
        log_.line(line);
    }

    Options o_;
    Sink& sink_;
    Log& log_;
    Cluster cluster_;                               // drawn for, or about to be
    const Layout* l_;
    Recogniser rec_;
    Cluster stored_;                                // on flash
    ClusterStore* store_;
    bool recognises_, saveTried_, wasDown_;
    bool assumed_;                                  // there is a type to draw for, be it one that no answer confirmed
    int planeW_, planeH_; bool planePair_;          // a 6WB HUD's drawing area, and whether 20 is the same size as 1F
    unsigned planeShown_;                           // which of the two is seen, 0 none
    unsigned moves_;                                // Terminal::moves() as last looked at
    long long againMs_, movedMs_;                   // the fields are due to be shown again, and last were
    long long holdMs_, holdUntil_;                  // a 6WA-extended that takes the guidance away from the HUD when we draw
    long long stateMs_;                             // when the HUD's state was last asked for because it is off
    VehicleFeed feed_;
    Terminal term_;
    State state_;
    bool shown_;
    long long linkSince_, lastDraw_, lastRefresh_;
    std::string shownRpm_, shownStreet_;
    int shownBar_;
    bool guidanceOn_;
    int gets_;
    long long lastGet_;
    long long drawingSince_, navMs_, quietSince_;   // navMs_: the phone last guided (-1: not lately)
    bool routeText_;                                // "Route start" stands on the street line
    enum { kDialKey = 0x100000, kSportKey = 0x200000 };
    int drawn_;                                     // what stands in the arrow's place (wanted()), 0 nothing
    int gearSeen_;
    char gear_;
    bool leverOn_; char letter_;                    // D, S or M (heardLetter())
    int modeSeen_;
    int driveMode_;
    long long shownAt_;                             // when the fields were last shown
    Answer answer_;
    const char* why_;
    DrawGuard *guard_, *gearGuard_, *dialGuard_, *sportGuard_;
    bool refused_, gearRefused_, dialRefused_, sportRefused_;
    int lit_;                                       // design C / D: the lit segments, -1 not drawn yet
    long long dialMs_;                              // when the dial / sport was last drawn
    bool barHidden_;                                // BMW's bar is hidden: the dial or sport stands there
    unsigned errorsBefore_;
    bool confirmed_, redraw_;                       // chooseForm()
    int again_;                                     // tryAgain()
    long long refusedMs_;
    bool sportTextHidden_;                          // Sport emptied the dist/unit texts
    struct Test { bool on, asked, drawn, summed; long long ms; };
    Test test_[kTestCount];                         // Diagnostics > Area test
    long long wideHiddenMs_;                        // when 15/16 was last hidden, -1 never
    unsigned scanNext_;                             // next handle for area test 3
    bool scanHudSent_;                              // 82/02 probe sent
    long long frame3PrepMs_;                        // area test 2's 1 s off-window before swapping frames, -1 none
    bool frameSwapped_;                             // area test 2 swapped the frames 1 and 3 and has not undone it yet
    bool undoWaits_;                                // that swap, or the undoing of a test, may still be in the send queue
};

// the whys the page has a code for (code())
const char* const App::kWhyAsking = "asking which cluster this is";
const char* const App::kWhyUnknown = "the cluster was not recognised";
const char* const App::kWhyNoHud = "this car has no head-up display";
const char* const App::kWhyInCluster = "the guidance is in the cluster, not in the HUD";
const char* const App::kWhyNotSaved = "the cluster's type could not be kept";

}

#endif
