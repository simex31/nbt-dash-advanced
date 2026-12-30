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
#include "apps/nbt-hud/gear.hpp"
#include "apps/nbt-hud/picture.hpp"

namespace hud {

// ---- messages ------------------------------------------------------------------------------------------------------

struct In {                       // a message heard on MOST (a copy: the DSI buffer is gone after the callback)
    uint16_t src, dst;
    uint8_t fblock, inst;
    uint16_t fkt;
    uint8_t op;
    std::vector<uint8_t> data;
};

struct Out {                      // a message to send (platform/most-dsi/most/msg.hpp Msg, without the client's fields)
    uint16_t dst;
    uint8_t fblock, inst;
    uint16_t fkt;
    uint8_t op;
    uint32_t tx, varTag;
    std::vector<uint8_t> data;
};

class Sink {                      // where Out goes: the MOST client in the car, a list in the tests
public:
    virtual ~Sink() {}
    virtual void send(const Out& m) = 0;
    virtual unsigned waiting() { return 0; }   // commands not sent yet: the dial is not drawn on top of them
};

class Log {
public:
    virtual ~Log() {}
    virtual void line(const char* text) = 0;
};

// what the app needs to know about the head unit, read every step (files in the car, plain flags in the tests)
struct World {
    bool linkUp;          // the MOST client is registered
    bool navActive;       // the phone guides: nav.state younger than 15 s with status 1 (or 3, rerouting)
    bool hmiDown;         // iDrive is restarting (BimmerConnect Lite's marker)
    int gear;             // iDrive's driving.gear (gear.hpp), 0 not known
    bool stop;            // the stop file, a USB disable file, a signal or the time limit
    bool listening;       // messages are taken in; the installed service takes none while the HUD rpm is off
    bool settling;        // just switched on: listening first, whether somebody else draws, before anything is sent
    World() : linkUp(false), navActive(false), hmiDown(false), gear(0), stop(false), listening(true), settling(false) {}
};

const uint8_t kVehicle = 0x05, kTerminal = 0x82, kNavStd = 0x52;
const uint16_t kEngineSpeed2 = 0x0CD0;
const uint16_t kKombiUsual = 0x0101;
enum { kOpSet = 0x0, kOpStart = 0x0, kOpGet = 0x1, kOpStartResultAck = 0x6, kOpErrorAck = 0x9, kOpStatus = 0xC, kOpResultAck = 0xD,
       kOpError = 0xF };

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
    bool barAck;          // the bar with a confirmation, as before (HUD settings > Config): nbt_cluster hears these and waits 20 s
    char gear;            // HUD settings > Config: 0 none, 'A' as text above the rpm, 'B' drawn large, 'C' in the rpm dial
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
    enum { kPend = 128, kMatchMs = 8000, kBurstMs = 3000, kBurstCount = 4, kYieldMs = 20000, kRefuseAfter = 5,
           kBars = 2 * kBurstCount - 1,
           kStartLateMs = 2000,     // on a cluster that answers a Start all the same: a drawn gear waits in the send queue
           kConfirms = 3,           // so many answers to bars sent as a Start show that it does
           kSilentMs = 3000,        // no answer to our first shapes for so long: this cluster gives none, and every
                                    // later one is somebody else's. The dial is drawn so often that ours would hide them
           kStartMatchMs = 500 };   // a bar sent as a Start gets no answer: a later one is somebody else's (answers take 223 ms)

    Terminal() : kombi_(kKombiUsual), kombiSure_(false), next_(0), matchedMs_(0), yieldUntil_(0), lastForeign_(-1), burstStart_(-1),
                 burstCount_(0), acks_(0), errors_(0), streak_(0), foreign_(0), sent_(0), lastAckMs_(-1), lastAnswerMs_(-1000),
                 drewMs_(-1), drewBeforeMs_(-1), bars_(0), waitsFrom_(-1),
                 barStarts_(false), barErrorSaid_(false), barConfirmed_(0),
                 firstShapeMs_(-1), shapesConfirmed_(0), shapeErrors_(0), shapeAcks_(0), startsRefused_(false) {
        memset(pend_, 0, sizeof pend_);
        memset(barMs_, 0, sizeof barMs_);
        memset(testAcks_, 0, sizeof testAcks_);
        memset(testErrors_, 0, sizeof testErrors_);
        memset(testSize_, 0, sizeof testSize_);
        lastAnswer_.fkt = 0;
    }

    uint16_t kombi() const { return kombi_; }

    void sent(const Out& m, long long now) {
        ++sent_;
        Pending& p = pend_[next_++ % kPend];
        p.fkt = m.fkt; p.inst0 = m.data.size() > 0 ? m.data[0] : 0; p.inst1 = m.data.size() > 1 ? m.data[1] : 0;
        p.ms = now; p.used = false; p.valid = true;
        p.start = m.op == kOpStart;
        // with the bar hidden only the shapes say that drawings go out as a Start
        if (m.fkt == 0x227 || (isShape(m.fkt) && p.start)) barForm(p.start);
        if (p.start && isShape(m.fkt) && firstShapeMs_ < 0) firstShapeMs_ = now;
    }

    // one message of FBlock 0x82 from anyone
    void take(const In& m, long long now, Log& log) {
        if (m.fblock != kTerminal || m.inst != 0) return;
        if ((m.src & 0xFF00u) != 0x0100u) return;            // only the cluster answers (0101, 0102 in some cars)
        if (!kombiSure_ && (m.op == kOpResultAck || m.op == kOpStatus)) {
            if (m.src != kombi_) {
                char line[80];
                snprintf(line, sizeof line, "cluster answers from %04X, not %04X", m.src, kombi_);
                log.line(line);
            }
            kombi_ = m.src; kombiSure_ = true;
        }
        if (m.src != kombi_) return;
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
            if (!match(m, now, true)) return;                  // somebody else's
            ++errors_;
            // "no such operation" is about the form, not the shape: it must not switch the dial off
            if (isShape(m.fkt) && !(m.op == kOpError && byteAt(m, 0) == kNoSuchOp)) ++shapeErrors_;
            if (barErrorSaid_) return;
            barErrorSaid_ = true;
            char line[140];
            snprintf(line, sizeof line, "cluster error %X for our %03X without confirmation: %02X %02X %02X %02X (try "
                     "HUD settings > Config)", m.op, m.fkt, byteAt(m, 0), byteAt(m, 1), byteAt(m, 2), byteAt(m, 3));
            log.line(line);
            return;
        }
        // a picture's error names no area (0C 01: too long for its channel; 06 04: its file type): the function has to do
        if (m.fkt == kAddPicture && (m.op == kOpErrorAck || m.op == kOpError)) {
            const Pending* const p = waitingPicture(now);
            if (!p) return;
            const int i = testOf(p->inst1);
            char line[120];
            snprintf(line, sizeof line, "area test %d: the picture for area %02X refused, error %X: %02X %02X %02X", i + 1, p->inst1, m.op,
                     byteAt(m, 0), byteAt(m, 1), byteAt(m, 2));
            log.line(line);
            if (i >= 0) ++testErrors_[i];
            return;
        }
        const int test = ofTest(m);
        if (m.op == kOpErrorAck && test >= 0) {          // says nothing about the rpm's fields
            if (!match(m, now, true) || ++testErrors_[test] > 12) return;
            char line[120];
            snprintf(line, sizeof line, "area test %d: area %02X refused %03X: %02X %02X %02X %02X", test + 1, byteAt(m, 1),
                     m.fkt, byteAt(m, 0), byteAt(m, 1), byteAt(m, 2), byteAt(m, 3));
            log.line(line);
            return;
        }
        if (m.op == kOpErrorAck) {
            if (match(m, now, true)) {
                ++errors_;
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
            // nbt_cluster hears these answers too, and takes them for the iDrive navigation's
            if (m.fkt == 0x227 || isShape(m.fkt)) ourDrawing(now);
            if (test >= 0) {
                ++testAcks_[test];
                if (m.fkt == kImageGetSize) heardSize(m, log);
                if (m.fkt == kAddPicture) {
                    char line[96];
                    snprintf(line, sizeof line, "area test %d: the picture for area %02X confirmed after %lld ms", test + 1, byteAt(m, 1),
                             now - matchedMs_);
                    log.line(line);
                }
                return;
            }
            ++acks_; streak_ = 0; lastAckMs_ = now;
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
    // HUD settings > Area test (area_test.hpp)
    enum { kImageGetSize = 0xC04, kAddPicture = 0xC05 };
    unsigned testAcks(int i) const { return testAcks_[i]; }
    unsigned testErrors(int i) const { return testErrors_[i]; }
    void forgetTest(int i) { testAcks_[i] = testErrors_[i] = 0; }
    bool testSize(int i, int& w, int& h) const {
        if (!testSize_[i][0]) return false;
        w = testSize_[i][0]; h = testSize_[i][1];
        return true;
    }
    unsigned sentCount() const { return sent_; }

private:
    struct Pending { uint16_t fkt; uint8_t inst0, inst1; long long ms; bool used, valid, start; };
    // an answer about a test area. 09, 0A and 0B are shown with the rpm's fields too (kSubs): that is no test
    static int ofTest(const In& m) {
        if (m.data.size() < 2 || m.data[0] || (m.fkt == 0x204 && m.data[1] >= 0x09 && m.data[1] <= 0x0B)) return -1;
        return testOf(m.data[1]);
    }
    // [area] and the width and height; a 7-byte answer has one byte more before them (nbt_cluster, cluster_detect.hpp)
    void heardSize(const In& m, Log& log) {
        const size_t at = m.data.size() >= 7 ? 3 : 2;
        if (m.data.size() < at + 4) return;
        const int w = int(byteAt(m, at) << 8 | byteAt(m, at + 1)), h = int(byteAt(m, at + 2) << 8 | byteAt(m, at + 3));
        const int i = testOf(m.data[1]);
        char line[80];
        snprintf(line, sizeof line, "area test %d: area %02X is %d x %d", i + 1, m.data[1], w, h);
        log.line(line);
        if (w >= 16 && h >= 16 && w <= 2000 && h <= 2000) { testSize_[i][0] = w; testSize_[i][1] = h; }
    }
    enum { kNoSuchOp = 0x04 };
    static bool isShape(uint16_t fkt) { return fkt == 0x21D || fkt == 0x20E; }
    bool startedLately(uint16_t fkt, long long now) const {
        for (unsigned i = 0; i < kPend; ++i)
            if (pend_[i].valid && pend_[i].start && pend_[i].fkt == fkt && now - pend_[i].ms < kStartLateMs) return true;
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
        return !p.start ? kMatchMs : barConfirmed_ >= unsigned(kConfirms) ? kStartLateMs : kStartMatchMs;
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
            if (!p.valid || p.used || p.fkt != m.fkt || now - p.ms >= matchMs(p) || (silent && p.start)) continue;
            if (toStart ? !p.start : m.data.size() >= 2 && (m.data[0] != p.inst0 || m.data[1] != p.inst1)) continue;
            p.used = true; matchedMs_ = p.ms;
            if (p.start && !error && isShape(m.fkt)) ++shapesConfirmed_;
            return true;
        }
        return false;
    }

    uint16_t kombi_;
    bool kombiSure_;
    Pending pend_[kPend];
    unsigned next_;
    long long matchedMs_;                // when the command of the last match() was sent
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
    unsigned testAcks_[kTestAreas], testErrors_[kTestAreas];
    int testSize_[kTestAreas][2];
};

// ---- the F15's fields ----------------------------------------------------------------------------------------------

// A 6WA whose BMW navigation uses the colour HUD's areas (nbt_cluster.cpp kF15Hud, from SFGtoha's F15, PR 10, and
// Rainer's F11, discussion 56): the container 0x01, distance 0x10, unit 0x0D, street 0x0C, bar 0x13, the arrow pair
// 0x04 / 0x05. Distance, unit and bar show only while the sub-containers kSubs are visible.
struct Layout { unsigned area, dist, unit, street, bar, drawA, drawB; };
const Layout kF15 = { 0x01, 0x10, 0x0D, 0x0C, 0x13, 0x04, 0x05 };
const unsigned kSubs[] = { 0x09, 0x0A, 0x0B, 0x0F, 0x11, 0x13, 0x14 };
const size_t kSubCount = sizeof kSubs / sizeof kSubs[0];

inline void put16(std::vector<uint8_t>& b, unsigned v) { b.push_back(uint8_t(v >> 8)); b.push_back(uint8_t(v)); }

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
// a picture over the whole area; number: 1 to 200
inline Out picture(uint16_t kombi, unsigned area, uint8_t number, const std::vector<uint8_t>& packed) {
    std::vector<uint8_t> b; put16(b, area); put16(b, 0); put16(b, 0);
    b.push_back(1); b.push_back(1); b.push_back(1); b.push_back(number);      // file type, part 1 of 1
    b.insert(b.end(), packed.begin(), packed.end());
    return terminal(kombi, Terminal::kAddPicture, b);
}
// how large an area is, asked as nbt_cluster does
inline Out askSize(uint16_t kombi, unsigned area) { return style(kombi, Terminal::kImageGetSize, area, 1); }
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
           kRestMs = 3000,       // an area hidden and shown again at once can stay dark (nbt-aacp, PR 462)
           kTestSumMs = 3000,    // and counts the answers so long after its drawing
           kNoticeMs = 1000 };   // nbt_cluster looks every 100 ms, we too: it may have drawn before we noticed
    // whether the cluster carries out what we send: a HUD it does not know may leave every command unanswered
    enum Answer { kAwaited, kAnswered, kNoAnswer };

    App(const Options& o, Sink& sink, Log& log)
        : o_(o), sink_(sink), log_(log), state_(kListening), shown_(false), linkSince_(-1), lastDraw_(-1),
          lastRefresh_(-1), shownRpm_(), shownBar_(-1), guidanceOn_(false), gets_(0), lastGet_(-1),
          drawingSince_(-1), navMs_(-1), quietSince_(-1), routeText_(false),
          drawn_(0), gearSeen_(0), gear_(0), shownAt_(-1), answer_(kAwaited),
          why_(o.draw ? "start" : "switched off"), guard_(0), gearGuard_(0), dialGuard_(0), refused_(false),
          gearRefused_(false), dialRefused_(false), lit_(-1), dialMs_(-1), barHidden_(false), errorsBefore_(0),
          confirmed_(false), redraw_(false), again_(0), refusedMs_(-1), left_(false), leftMs_(-1), leftAcks_(0), leftErrors_(0) {
        for (int i = 0; i < kTestAreas; ++i) { const Test none = {false, false, false, false, 0, -1}; test_[i] = none; }
        char line[160];
        snprintf(line, sizeof line, "options: %s%s%s, full bar at %d rpm, stops after %d min",
                 o.draw ? "draw the rpm in the HUD" : "HUD rpm off (nothing is sent)",
                 o.guidanceActive ? ", route guidance active while drawing" : "",
                 o.getRpm ? ", may ask for EngineSpeed2" : "", o.maxRpm, o.minutes);
        log_.line(line);
    }

    // on the main thread, for each message the callback thread queued
    void take(const In& m, long long now) {
        feed_.take(m, now, log_);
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
        again_ = 0; refusedMs_ = -1;
        refused_ = gearRefused_ = dialRefused_ = false;
    }
    bool drawing() const { return o_.draw; }
    bool shown() const { return shown_; }      // our fields stand in the HUD: a stop still has to hide them
    bool guardFailed() const { return refused_; }   // the draw guard's mark could not be written: nothing is drawn

    // the checkbox in HUD settings > Config (its file, read as the draw file): the bar with or without confirmation
    void setBarAck(bool on) {
        if (on == o_.barAck) return;
        o_.barAck = on;
        log_.line(on ? "bar: with confirmation (HUD settings > Config)" : "bar: without confirmation");
    }

    // HUD settings > Config: the gear's design; > Bar max rpm: a full bar's rpm
    void setGear(char design) {
        if (design == o_.gear) return;
        o_.gear = design;
        log_.line(design == 'A' ? "gear: as text (A)" : design == 'B' ? "gear: drawn large (B)" :
                  design == 'C' ? "gear: in the rpm dial (C)" : "gear: not shown");
    }
    void setMaxRpm(int rpm) {
        if (rpm == o_.maxRpm) return;
        o_.maxRpm = rpm;
        char line[48]; snprintf(line, sizeof line, "full bar at %d rpm", rpm); log_.line(line);
    }

    // HUD settings > Area test: one of its checkboxes
    void setTest(int i, bool on) {
        if (on == test_[i].on) return;
        test_[i].on = on;
        char line[80];
        snprintf(line, sizeof line, "area test %d (areas %02X and %02X): %s", i + 1, testArea(i).a, testArea(i).b, on ? "ticked" : "unticked");
        log_.line(line);
    }

    // and its fourth, which takes the drawn gear's place while ticked
    void setLeftTest(bool on) {
        if (on == left_) return;
        left_ = on;
        log_.line(on ? "area test 4 (left of the arrow's area 04 and 05): ticked" : "area test 4 (left of the arrow's area 04 and 05): unticked");
    }

    // the installed service's draw guard (draw_guard.hpp): asked before the HUD is first written to in a run
    void setGuard(DrawGuard* guard) { guard_ = guard; }
    // the same for the drawn gear (design B): shapes and swaps, which the rpm's proof says nothing about
    void setGearGuard(DrawGuard* guard) { gearGuard_ = guard; }
    // and for the dial (design C), which is drawn over and over
    void setDialGuard(DrawGuard* guard) { dialGuard_ = guard; }
    bool gearDrawn() const { return state_ == kDrawing && drawn_ > 0 && drawn_ < kDialKey; }
    bool dialDrawn() const { return state_ == kDrawing && drawn_ >= kDialKey; }

    void step(const World& w, long long now) {
        if (w.listening) feed_.summary(now, log_); else feed_.pause();
        if (state_ == kStopped) return;
        if (w.linkUp && linkSince_ < 0) linkSince_ = now;
        if (!w.linkUp) linkSince_ = -1;
        if (w.stop) {
            if (shown_ && w.linkUp && !w.hmiDown) leave(now);
            enter(kStopped, "stop asked", now);
            return;
        }
        maybeGet(w, now);
        heardGear(w.gear);
        if (!o_.draw || refused_) {
            if (shown_ && w.linkUp && !w.hmiDown) leave(now);
            shown_ = false; quietSince_ = -1;
            enter(kListening, refused_ ? "the draw guard's mark could not be written" : "switched off", now);
            return;
        }
        if (w.navActive) navMs_ = now;
        else if (navMs_ >= 0 && now - navMs_ >= kNavHoldMs) { navMs_ = -1; term_.forgetOthers(); }
        tryAgain(now);
        const char* why = 0;
        bool phone = false, others = false;
        if (!w.linkUp) why = "no MOST link";
        else if (w.hmiDown) why = "iDrive is restarting";
        else if (w.settling) why = "just switched on";
        else if (term_.refused()) why = "the cluster refuses our commands";
        else if (navMs_ >= 0) { why = "the phone guides"; phone = true; }
        else if (term_.othersDraw(now)) { why = "someone else draws"; others = true; }
        else if (feed_.rpmMs() < 0) why = "no rpm heard yet";
        else if (now - feed_.rpmMs() > kFreshMs) why = "rpm not fresh";
        if (why) {
            // iDrive down or no link: send nothing at all, the state is lost anyway
            if (shown_ && w.linkUp && !w.hmiDown) {
                if (phone && quietSince_ < 0) { quietSince_ = now; routeStart(now); }
                if (phone && !othersTook() && now - quietSince_ < kQuietMs) {   // quiet: "Route start" or the last rpm stands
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
    Confirm confirm() const { return term_.startsRefused() ? kConfirmNeeded : o_.barAck ? kConfirmChosen : kConfirmOff; }

    // one line for /fs/ram3/nbthud-status
    std::string status(long long now) const {
        static const char* const names[] = {"off", "drawing", "aside", "stopped"};
        char b[256];
        const long long age = feed_.rpmMs() < 0 ? -1 : now - feed_.rpmMs();
        snprintf(b, sizeof b, "code=%d confirm=%d state=%s why=%s rpm=%d rpm_age_ms=%lld rpm_msgs=%u kinds=%d kombi=%04X sent=%u acks=%u "
                 "refused=%u foreign=%u", int(code()), int(confirm()), names[state_], why_,
                 feed_.rpm(), age, feed_.rpmCount(), feed_.kinds(), term_.kombi(), term_.sentCount(), term_.acks(),
                 term_.errors(), term_.foreign());
        return b;
    }

    Code code() const {
        if (state_ == kStopped) return kCodeStopped;
        if (state_ == kDrawing)   // "showing" only once the cluster confirmed it
            return answer_ == kAnswered ? kCodeDrawing : answer_ == kNoAnswer ? kCodeNoAnswer : kCodeStarting;
        if (state_ == kListening) return kCodeListening;
        if (!strcmp(why_, "the phone guides")) return kCodePhone;
        if (!strcmp(why_, "someone else draws")) return kCodeOthers;
        if (!strcmp(why_, "no rpm heard yet")) return kCodeNoRpm;
        if (!strcmp(why_, "rpm not fresh")) return kCodeRpmStale;
        if (!strcmp(why_, "the cluster refuses our commands")) return kCodeRefused;
        if (!strcmp(why_, "iDrive is restarting")) return kCodeHmiDown;
        if (!strcmp(why_, "no MOST link")) return kCodeNoLink;
        return kCodeStarting;
    }

private:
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
        const Answer a = ack >= drawingSince_ && now - ack <= kAnswerMs ? kAnswered :
                         now - (ack > drawingSince_ ? ack : drawingSince_) > kAnswerMs ? kNoAnswer : kAwaited;
        if (a == answer_) return;
        if (a == kNoAnswer) log_.line("the cluster has not answered our commands for 5 s: the HUD may show nothing");
        else if (a == kAnswered) log_.line("the cluster answers our commands");
        answer_ = a;
        // the car just started and the cluster woke up after us: what the 3 s refresh does not repeat goes out once more
        if (a == kAnswered && ack - shownAt_ > kLateMs) {
            const uint16_t k = term_.kombi();
            send(textUtf16(k, kF15.unit, "rpm"), now); send(textLatin1(k, kF15.unit, "rpm"), now);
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
    void send(const Out& m, long long now) {
        sink_.send(m);
        if (m.fblock == kTerminal) term_.sent(m, now);
    }
    void subs(bool on, long long now) {
        for (size_t i = 0; i < kSubCount; ++i)
            send(visible(term_.kombi(), kSubs[i], on && !(barHidden_ && kSubs[i] == kF15.bar)), now);
    }
    // the fields we use made visible, the arrow pair emptied (a ghost of the last turn must not stand beside the rpm)
    void show(long long now) {
        const uint16_t k = term_.kombi();
        barHidden_ = false;
        send(clear(k, kF15.drawA), now); send(clear(k, kF15.drawB), now);
        send(textUtf16(k, kF15.street, ""), now);
        send(visible(k, kF15.area, true), now);
        send(visible(k, kF15.dist, true), now);
        send(visible(k, kF15.unit, true), now);
        send(visible(k, kF15.street, true), now);
        shownStreet_.clear();
        subs(true, now);
        send(textUtf16(k, kF15.unit, "rpm"), now); send(textLatin1(k, kF15.unit, "rpm"), now);
        if (o_.guidanceActive) { send(guidance(k, true), now); guidanceOn_ = true; }
        shown_ = true; shownRpm_.clear(); shownBar_ = -1; lastRefresh_ = now; lastDraw_ = -1;
        routeText_ = false; drawn_ = 0; shownAt_ = now;
        for (int i = 0; i < kTestAreas; ++i) { test_[i].asked = test_[i].drawn = false; }
    }
    void send2(const Out& a, const Out& b, long long now) { send(a, now); send(b, now); }
    void showTest(int i, bool on, long long now) {
        const TestArea& t = testArea(i);
        send2(visible(term_.kombi(), t.a, on), visible(term_.kombi(), t.b, on), now);
    }
    void eraseTest(int i, long long now) {
        const TestArea& t = testArea(i);
        send2(clear(term_.kombi(), t.a), clear(term_.kombi(), t.b), now);
        const unsigned both[] = {t.a, t.b};
        for (int n = 0; n < 2; ++n)                 // those among kSubs stay visible, as before the test
            if (both[n] < 0x09 || both[n] > 0x0B) send(visible(term_.kombi(), both[n], false), now);
        test_[i].asked = test_[i].drawn = false; test_[i].hiddenMs = now;
    }
    void eraseTests(long long now) { for (int i = 0; i < kTestAreas; ++i) if (test_[i].drawn) eraseTest(i, now); }
    // the same picture into both areas of the pair, then both shown
    void sendTestPicture(int i, int w, int h, bool known, long long now) {
        const uint16_t k = term_.kombi();
        const TestArea& t = testArea(i);
        Test& s = test_[i];
        s.drawn = true; s.summed = false; s.ms = now;
        char line[160];
        const std::vector<uint8_t> packed = w <= 400 && h <= 300 ? packPicture(testPicture(w, h)) : std::vector<uint8_t>();
        if (packed.empty() || packed.size() > size_t(kPictureMax)) {
            snprintf(line, sizeof line, "area test %d: no picture sent, %d x %d is too large for one", i + 1, w, h);
            log_.line(line);
            return;
        }
        send2(clear(k, t.a), clear(k, t.b), now);
        send(picture(k, t.a, 1, packed), now); send(picture(k, t.b, 1, packed), now);
        showTest(i, true, now);
        snprintf(line, sizeof line, "area test %d: a picture of %d x %d (%s), %u bytes, sent into %02X and %02X", i + 1, w, h,
                 known ? "the cluster's size" : "a guess, no size heard", unsigned(packed.size()), t.a, t.b);
        log_.line(line);
    }
    // one step of one test, with the send queue empty: the size asked, then the same drawing into both areas of the pair,
    // whichever of them is seen, then what the cluster said to it. True when something was sent
    bool testStep(long long now) {
        for (int i = 0; i < kTestAreas; ++i) {
            Test& s = test_[i];
            const TestArea& t = testArea(i);
            const uint16_t k = term_.kombi();
            char line[120];
            if (!s.on) {
                if (s.drawn) { eraseTest(i, now); return true; }
                s.asked = false;
                continue;
            }
            if (term_.othersDrewOnceSince(now - kNoticeMs)) continue;
            if (!s.asked && s.hiddenMs >= 0 && now - s.hiddenMs < kRestMs) continue;
            if (!s.asked) {
                term_.forgetTest(i);
                send2(askSize(k, t.a), askSize(k, t.b), now);
                s.asked = true; s.ms = now;
                return true;
            }
            int w = t.w, h = t.h;
            const bool known = term_.testSize(i, w, h);
            if (!s.drawn) {
                if (!known && now - s.ms < kSizeMs) continue;
                if (testTakesPicture(i)) { sendTestPicture(i, w, h, known, now); return true; }
                const std::vector<Shape> shapes = testShapes(i, w, h);
                for (int half = 0; half < 2; ++half) {
                    const unsigned area = half ? t.b : t.a;
                    send(clear(k, area), now);
                    send(style(k, 0x219, area, 0), now); send(style(k, 0x21B, area, 4), now);
                    for (size_t n = 0; n < shapes.size(); ++n) send(polygon(k, area, unsigned(n), shapes[n], true), now);
                }
                showTest(i, true, now);
                s.drawn = true; s.summed = false; s.ms = now;
                snprintf(line, sizeof line, "area test %d: number %d and a frame of %d x %d (%s) sent into %02X and %02X", i + 1,
                         i + 1, w, h, known ? "the cluster's size" : "a guess, no size heard", t.a, t.b);
                log_.line(line);
                return true;
            }
            if (!s.summed && now - s.ms >= (testTakesPicture(i) ? kPictureSumMs : kTestSumMs)) {
                s.summed = true;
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
    // the bar and the shapes ask for a confirmation: chosen in HUD settings > Config, or the cluster takes them only so.
    // A change sends both once more: what went out the other way may never have been drawn
    void chooseForm() {
        const bool now = o_.barAck || term_.startsRefused();
        if (now == confirmed_) return;
        confirmed_ = now; shownBar_ = -1; redraw_ = drawn_ != 0;
        if (now) term_.confirmationAsked();
    }
    // design B, without flicker: into the hidden area 04, swapped in, then the same into 05 and swapped back. It always
    // ends in 05 with 04 empty: nbt_cluster draws a route's first arrow into 04 without emptying it, swaps, and empties 05,
    // so nothing of the gear stays beside the arrow. Without confirmation where the cluster takes that, as the bar:
    // nbt_cluster takes confirmed drawings for the iDrive navigation
    void drawGear(long long now) {
        drawInArrow(gearShapes(gear_), gear_, confirmed_, now);
    }
    void drawInArrow(const std::vector<Shape>& shapes, int key, bool ack, long long now) {
        const uint16_t k = term_.kombi();
        for (int pass = 0; pass < 2; ++pass) {
            const unsigned to = pass ? kF15.drawB : kF15.drawA, from = pass ? kF15.drawA : kF15.drawB;
            send(clear(k, to), now);
            send(style(k, 0x219, to, 0), now); send(style(k, 0x21B, to, 4), now);   // no line, BMW's white
            for (size_t i = 0; i < shapes.size(); ++i) send(polygon(k, to, unsigned(i), shapes[i], ack), now);
            send(swap(k, from, to, ack), now);
        }
        send(clear(k, kF15.drawA), now);
        if (!drawn_) send(visible(k, kF15.drawB, true), now);   // at once, not with the next refresh
        drawn_ = key; redraw_ = false;
    }
    void drawLeft(long long now) {
        leftAcks_ = term_.shapeAcks(); leftErrors_ = term_.shapeErrors(); leftMs_ = now;
        drawInArrow(leftShapes(), kLeftKey, true, now);
        char line[160];
        snprintf(line, sizeof line, "area test 4: 4 at x %d, then 5, 6 and 7 each %d further left, sent into 04 and 05",
                 int(kLeftFirst), int(kLeftStep));
        log_.line(line);
    }
    void sumLeft(long long now) {
        if (leftMs_ < 0 || now - leftMs_ < kTestSumMs) return;
        leftMs_ = -1;
        char line[100];
        snprintf(line, sizeof line, "area test 4: %u shapes confirmed, %u refused", term_.shapeAcks() - leftAcks_,
                 term_.shapeErrors() - leftErrors_);
        log_.line(line);
    }
    // design C, the same way: first what is seen, then the other area. The colour and "no line" stay with an area over a
    // clear (nbt_cluster sends them when they change), so they go out with the first drawing only
    void drawDial(int key, long long now) {
        const uint16_t k = term_.kombi();
        const std::vector<Shape> shapes = dialShapes(lit_, gear_);
        for (int pass = 0; pass < 2; ++pass) {
            const unsigned to = pass ? kF15.drawB : kF15.drawA, from = pass ? kF15.drawA : kF15.drawB;
            send(clear(k, to), now);
            if (drawn_ < kDialKey || redraw_) { send(style(k, 0x219, to, 0), now); send(style(k, 0x21B, to, 4), now); }
            for (size_t i = 0; i < shapes.size(); ++i) send(polygon(k, to, unsigned(i), shapes[i], confirmed_), now);
            send(swap(k, from, to, confirmed_), now);
        }
        send(clear(k, kF15.drawA), now);
        if (!drawn_) send(visible(k, kF15.drawB, true), now);
        drawn_ = key; dialMs_ = now; redraw_ = false;
    }
    // BMW's bar makes room for the dial, and comes back whenever the dial is not there
    void hideBar(bool hidden, long long now) {
        if (hidden == barHidden_) return;
        barHidden_ = hidden; shownBar_ = -1;
        send(visible(term_.kombi(), kF15.bar, !hidden), now);
    }
    // the drawing wanted now: 0 none, a gear's letter (B), or the dial with its segments and gear (C)
    int wanted() {
        if (left_) return kLeftKey;
        if (o_.gear == 'B') return gear_;
        if (o_.gear != 'C') return 0;
        if (redraw_) errorsBefore_ = term_.shapeErrors();       // those were for the other form
        if (drawn_ < kDialKey) { lit_ = -1; errorsBefore_ = term_.shapeErrors(); }
        else if (!dialRefused_ && term_.shapeErrors() - errorsBefore_ >= unsigned(kDialErrors)) {
            dialRefused_ = true;
            log_.line("the cluster refuses the dial's shapes: the bar again until the HUD rpm is switched on again");
        }
        if (dialRefused_) return 0;
        lit_ = dialLit(feed_.rpm(), o_.maxRpm, lit_);
        return kDialKey + lit_ * 256 + gear_;
    }
    // not in one burst with the fields, and not when somebody just drew: a route may have begun, and its first arrow is
    // drawn only once
    bool mayDrawGear(long long now) {
        const bool dial = o_.gear == 'C';
        bool& refused = dial ? dialRefused_ : gearRefused_;
        DrawGuard* const guard = dial ? dialGuard_ : gearGuard_;
        if (now - shownAt_ < kGearAfterMs || term_.othersDrewOnceSince(now - kNoticeMs)) return false;
        if (left_) return true;                     // its tick does not outlive a restart: no guard
        if (refused) return false;
        if (!guard || guard->open()) return true;
        refused = true;
        log_.line(dial ? "draw guard: dial-attempt could not be written, no rpm dial until the HUD rpm is switched on again"
                       : "draw guard: gear-attempt could not be written, no drawn gear until the HUD rpm is switched on again");
        return false;
    }
    void eraseGear(long long now) {
        if (!drawn_) return;
        send(clear(term_.kombi(), kF15.drawA), now); send(clear(term_.kombi(), kF15.drawB), now);
        drawn_ = 0; redraw_ = false;
    }
    // "Route start" on the street line in place of the rpm, only while nbt_cluster surely waits: it sends a street once,
    // ours written after it would stay. Otherwise its arrows come at once. Texts only: a bar makes it wait longer
    void routeStart(long long now) {
        if (!term_.arrowsWait(now) || term_.othersDraw(now) || term_.othersDrewOnceSince(now - kNoticeMs)) return;
        const uint16_t k = term_.kombi();
        send(textUtf16(k, kF15.street, "Route start"), now);
        send(textUtf16(k, kF15.unit, ""), now); send(textLatin1(k, kF15.unit, ""), now);
        send(textUtf16(k, kF15.dist, ""), now); send(textLatin1(k, kF15.dist, ""), now);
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
        eraseTests(now);
        hideBar(false, now);                        // their bar, which we had hidden for the dial; draws nothing
        log_.line("HUD fields left to who draws now");
    }
    // as nbt_cluster's hide6wa: texts emptied, our fields hidden, the container last
    void hide(long long now) {
        const uint16_t k = term_.kombi();
        send(textUtf16(k, kF15.dist, ""), now); send(textLatin1(k, kF15.dist, ""), now);
        send(textUtf16(k, kF15.unit, ""), now); send(textLatin1(k, kF15.unit, ""), now);
        if (routeText_ || !shownStreet_.empty()) { send(textUtf16(k, kF15.street, ""), now); routeText_ = false; }
        eraseGear(now);
        eraseTests(now);
        send(bar(k, kF15.bar, 0, confirmed_), now);
        send(visible(k, kF15.street, false), now);
        subs(false, now);
        barHidden_ = false;
        send(visible(k, kF15.dist, false), now);
        send(visible(k, kF15.unit, false), now);
        send(visible(k, kF15.area, false), now);
        if (guidanceOn_) {
            // our 00 would close the HUD on the iDrive navigation's arrows while its own route still runs
            if (term_.othersDrewLately(now)) log_.line("route guidance active stays: the iDrive navigation drew lately");
            else send(guidance(k, false), now);
            guidanceOn_ = false;
        }
        shown_ = false;
        log_.line("HUD fields hidden");
    }
    void update(long long now) {
        if (lastDraw_ >= 0 && now - lastDraw_ < kEveryMs) return;
        // nothing new until everything before it went out: on a slow bus the HUD gets the newest rpm less often, instead
        // of a queue of old ones that fills up
        if (sink_.waiting()) return;
        const uint16_t k = term_.kombi();
        chooseForm();
        if (testStep(now)) { lastDraw_ = now; return; }
        if (now - lastRefresh_ >= kRefreshMs) {     // after a Check Control message the cluster may have hidden them
            send(visible(k, kF15.area, true), now);
            send(visible(k, kF15.dist, true), now);
            send(visible(k, kF15.unit, true), now);
            if (!shownStreet_.empty()) send(visible(k, kF15.street, true), now);
            subs(true, now);
            if (drawn_) send(visible(k, kF15.drawB, true), now);
            for (int i = 0; i < kTestAreas; ++i) if (test_[i].drawn) showTest(i, true, now);
            shownRpm_.clear(); shownBar_ = -1;
            lastRefresh_ = now;
        }
        // design A: the gear on the street line, above the rpm. The unit field beside the number has room for three digits
        // only (F15, 2026-12-28), so the rpm cannot go there. Not over a street somebody may just have written
        std::string street;
        if (o_.gear == 'A' && gear_) { street = gear_ >= '1' && gear_ <= '8' ? "D" : ""; street += gear_; }
        const std::string text = rpmText(feed_.rpm());
        const int value = barValue(feed_.rpm(), o_.maxRpm);
        bool any = false;
        if (text != shownRpm_) {
            send(textUtf16(k, kF15.dist, text), now); send(textLatin1(k, kF15.dist, text), now);
            shownRpm_ = text; any = true;
        }
        if (street != shownStreet_ && !term_.othersDrewOnceSince(now - kNoticeMs)) {
            send(textUtf16(k, kF15.street, street), now);
            shownStreet_ = street; any = true;
        }
        if (!barHidden_ && value != shownBar_) {
            send(bar(k, kF15.bar, value, confirmed_), now);
            shownBar_ = value; any = true;
        }
        const int want = wanted();
        const bool dial = want >= kDialKey;
        const bool ready = !dial || dialMs_ < 0 || now - dialMs_ >= kDialEveryMs;
        if ((want != drawn_ || redraw_) && ready && (!want || mayDrawGear(now))) {
            if (dial) drawDial(want, now); else if (want == kLeftKey) drawLeft(now); else if (want) drawGear(now); else eraseGear(now);
            any = true;
        }
        sumLeft(now);
        hideBar(drawn_ >= kDialKey, now);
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
    enum { kDialKey = 0x10000, kLeftKey = -1 };
    int drawn_;                                     // what stands in the arrow's place (wanted()), 0 nothing
    int gearSeen_;
    char gear_;
    long long shownAt_;                             // when the fields were last shown
    Answer answer_;
    const char* why_;
    DrawGuard *guard_, *gearGuard_, *dialGuard_;
    bool refused_, gearRefused_, dialRefused_;
    int lit_;                                       // design C: the lit segments, -1 not drawn yet
    long long dialMs_;                              // when the dial was last drawn
    bool barHidden_;                                // BMW's bar is hidden: the dial stands there
    unsigned errorsBefore_;
    bool confirmed_, redraw_;                       // chooseForm()
    int again_;                                     // tryAgain()
    long long refusedMs_;
    struct Test { bool on, asked, drawn, summed; long long ms, hiddenMs; };   // hiddenMs: last hidden, -1 never
    Test test_[kTestAreas];                         // HUD settings > Area test
    bool left_;                                     // its fourth
    long long leftMs_;                              // when it was drawn; -1 once its answers are counted
    unsigned leftAcks_, leftErrors_;                // the counts before it
};

}

#endif
