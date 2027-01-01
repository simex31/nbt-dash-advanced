// SPDX-License-Identifier: GPL-3.0-only
// D, S or M for the HUD, asked of the gearbox (HUD settings > Config, off at first).
//
// iDrive only has the gear (gear.hpp), so an 8-speed's unit 18 is asked for two identifiers through the head unit's diagnostic
// tunnel, the one NBT Dash reads through (core/tunnel.hpp). Both, and their values, are known from an F36 (docs/FINDINGS.md, D, S
// or M); whether this car's gearbox has them shows the first try, and every doubt shows no letter:
//   22 DA27  the lever: 6 bytes, the value in the third and fourth. 0 and 3 D, 1 R, 2 N, 4 to 6 the M/S gate, 7 M
//   22 4423  the shift program: 2 bytes. 2 and 3 sport, 0 and 8 manual
//
// The asking is a process of its own (lever_main.hpp), so a send that hangs or a fault in it holds up no drawing. Its rules:
//   - only while the service asks for it: engine running, rpm fresh, a forward gear in the HUD. The service's file goes stale
//     2.5 s after its last word
//   - one request at a time, 1.5 s apart, and the program only while the lever stands in the gate
//   - the lock that every tunnel reader takes is held from a request to its answer, about 60 ms on the F15, and no longer.
//     Another reader tries it once at its start and then after seconds, so NBT Dash's page is looked at first: while it asks for
//     values nothing is sent, and when it begins to, the lock is let go at once
//   - it is registered on the tunnel only while nobody else wants it: whether two programs may be at once is not known. When NBT
//     Dash's page asks, or another reader holds the lock, the process starts itself anew without a link, and comes back
//     5 s after they are done. The same when the HUD rpm is switched off, and, with long pauses and five times at most, when
//     the MOST link changes under it
//   - a busy lock: 10 s of rest. No answer: 5, 15, then 60 s, and after 6 in a row no more. Three refusals or answers of
//     another length: that request is not sent any more in this run. The same for the program alone after 6 without an
//     answer, 5 s apart, so that the lever is still asked for
#ifndef APPS_NBT_HUD_LEVER_HPP
#define APPS_NBT_HUD_LEVER_HPP

#include <stdio.h>
#include <string.h>
#include <string>
#include "apps/nbt-dash/reader/link.hpp"
#include "apps/nbt-hud/messages.hpp"
#include "core/tunnel.hpp"

namespace hud {

enum { kGearboxUnit = 0x18, kLeverDid = 0xDA27, kProgramDid = 0x4423, kLeverFreshMs = 5000, kProgramFreshMs = 6000, kLeverAskMs = 2500 };

// what both said last, and when; -1: nothing
struct Lever {
    int lever, program;
    long long leverMs, programMs;
    Lever() : lever(-1), program(-1), leverMs(0), programMs(0) {}
};

// 'D', 'S', 'M', or 0 when it is not known for sure
inline char leverLetter(const Lever& v, long long now) {
    if (v.lever < 0 || now < v.leverMs || now - v.leverMs > kLeverFreshMs) return 0;
    if (v.lever == 0 || v.lever == 3) return 'D';
    if (v.lever == 7) return 'M';
    if (v.lever < 4 || v.lever > 6 || v.program < 0 || now < v.programMs || now - v.programMs > kProgramFreshMs) return 0;
    return v.program == 2 || v.program == 3 ? 'S' : v.program == 0 || v.program == 8 ? 'M' : 0;
}
// the small RAM file between the two processes
inline std::string leverLine(const Lever& v) {
    char b[96];
    snprintf(b, sizeof b, "L1 %d %lld %d %lld\n", v.lever, v.leverMs, v.program, v.programMs);
    return b;
}
inline Lever parseLever(const char* text) {
    Lever v;
    int used = 0;
    if (sscanf(text, "L1 %d %lld %d %lld%n", &v.lever, &v.leverMs, &v.program, &v.programMs, &used) != 4 || text[used] != '\n') return Lever();
    return v;
}
// -1: not an answer to this identifier; -2: one of another length
inline int leverValue(unsigned did, const dash::Bytes& uds) {
    if (uds.size() < 3 || uds[0] != 0x62 || dash::be16(&uds[1]) != did) return -1;
    if (did == unsigned(kLeverDid)) return uds.size() == 3 + 6 ? int(dash::be16(&uds[5])) : -2;
    return uds.size() == 3 + 2 ? int(dash::be16(&uds[3])) : -2;
}

class TunnelLock {                // core/lock.hpp on the head unit
public:
    virtual ~TunnelLock() {}
    virtual bool take() = 0;
    virtual void release() = 0;
};

// what a process hands on to the one it becomes
struct LeverCarry {
    int links; bool noProgram; long long notBefore;
    LeverCarry() : links(0), noProgram(false), notBefore(0) {}
};

class LeverReader {
public:
    enum Leave { kStay, kForOthers, kForOff, kForLink };
    enum { kEveryMs = 1500, kProgramSoonMs = 300, kBusyMs = 10000, kRefusedMs = 5000, kReplyMs = 2000, kPendingMs = 5000,
           kStuckMs = 5000, kLinkMs = 15000, kRefusalsMax = 3, kMissesMax = 6, kAwayMs = 5000, kLinksMax = 5 };

    LeverReader(dash::Link& link, TunnelLock& lock, Log& log, const LeverCarry& carry = LeverCarry())
        : link_(link), lock_(lock), log_(log), carry_(carry), leave_(kStay), started_(false), ready_(false), held_(false), sending_(false), open_(false), over_(false),
          busySaid_(false), did_(0), startMs_(0), sentMs_(0), deadline_(0), due_(0), reads_(0), requests_(0) {
        for (int i = 0; i < 2; ++i) { refusals_[i] = misses_[i] = 0; said_[i].clear(); }
        if (carry.noProgram) refusals_[1] = kRefusalsMax;
    }

    // wanted: the service asks for it now; others: NBT Dash's page wants the tunnel, or another reader has it; on: the HUD rpm is
    // switched on. Never waits for anything. Once leave() says so nothing is done any more: the process has to start anew
    void step(long long now, bool wanted, bool others, bool on = true) {
        if (over_ || leave_) return;
        wanted = wanted && on;
        if (!started_) {
            if (others) carry_.notBefore = now + kAwayMs;
            if (!wanted || others || now < carry_.notBefore) return;
            started_ = true; startMs_ = now;
            if (!link_.start()) { linkLost(now, "the tunnel cannot be opened"); return; }
        }
        // at once, also in the middle of a request: what it still brings is not waited for
        if (others || !on) {
            close(); leave_ = others ? kForOthers : kForOff;
            log_.line(others ? "off the tunnel: NBT Dash or another app reads" : "off the tunnel: the HUD rpm is switched off");
            return;
        }
        if (const char* const why = link_.failure()) { linkLost(now, why); return; }
        if (!ready_) {
            if (link_.ready()) ready_ = true;
            else { if (now - startMs_ >= kLinkMs) linkLost(now, "no tunnel within 15 s"); return; }
        }
        if (sending_) {
            const int s = link_.sent();
            if (s < 0) { linkLost(now, "a send failed"); return; }
            if (s > 0) sending_ = false;
            else if (now - sentMs_ >= kStuckMs) { giveUp("a send did not return within 5 s"); return; }
        }
        dash::Bytes frame;
        for (int i = 0; i < 8 && link_.take(frame); ++i) if (!frame.empty()) answer(dash::unwrap(&frame[0], frame.size()), now);
        if (over_) return;
        if (open_ && now >= deadline_) { close(); missed(now, "no answer"); }
        if (!wanted) {
            if (open_) { close(); due_ = now + kPendingMs; }
            return;
        }
        if (open_ || sending_ || now < due_ || over_) return;
        if (!lock_.take()) {
            if (!busySaid_) log_.line("another app reads through the tunnel: the lever is asked for later");
            busySaid_ = true; due_ = now + kBusyMs;
            return;
        }
        busySaid_ = false; held_ = true;
        const bool gate = v_.lever >= 4 && v_.lever <= 6 && now - v_.leverMs < kLeverFreshMs;
        did_ = gate && did_ == unsigned(kLeverDid) && refusals_[1] < kRefusalsMax ? kProgramDid : kLeverDid;
        const uint8_t uds[] = {0x22, uint8_t(did_ >> 8), uint8_t(did_)};
        const dash::Bytes out = dash::wrap(kGearboxUnit, dash::Bytes(uds, uds + 3));
        if (out.empty() || !link_.send(out)) { linkLost(now, "a request could not be sent"); return; }
        ++requests_;
        open_ = sending_ = true; sentMs_ = now; deadline_ = now + kReplyMs;
    }

    const Lever& value() const { return v_; }
    unsigned reads() const { return reads_; }         // goes up with every value taken
    unsigned requests() const { return requests_; }
    bool over() const { return over_; }                // nothing is asked any more in this run
    bool connected() const { return started_ && !leave_; }
    // will the next step() open the link?
    bool wouldConnect(long long now, bool wanted, bool others) const { return !over_ && !started_ && wanted && !others && now >= carry_.notBefore; }
    Leave leave() const { return leave_; }
    // for the process this one becomes
    LeverCarry carry() const { LeverCarry c = carry_; c.noProgram = refusals_[1] >= kRefusalsMax; return c; }
    bool busy() const { return open_ || sending_; }

private:
    int which() const { return did_ == unsigned(kProgramDid); }
    void close() { open_ = false; if (held_) lock_.release(); held_ = false; }
    // the network went away or came back, or iDrive restarted: MOST registers a program once, so only a new process gets another link
    void linkLost(long long now, const char* why) {
        static const int pauses[] = {30000, 60000, 120000, 300000};
        if (++carry_.links >= kLinksMax) { giveUp(why); return; }
        close(); leave_ = kForLink;
        const int pause = pauses[carry_.links - 1];
        carry_.notBefore = now + pause;
        char line[140]; snprintf(line, sizeof line, "tunnel lost (%s): tried again in %d s, %d of %d", why, pause / 1000, carry_.links, int(kLinksMax) - 1);
        log_.line(line);
    }
    void giveUp(const char* why) {
        close(); over_ = true;
        char line[120]; snprintf(line, sizeof line, "D, S and M are not asked for any more: %s", why); log_.line(line);
    }
    void missed(long long now, const char* why) {
        static const int rests[] = {5000, 15000, 60000};
        int& misses = misses_[which()];               // each its own: a lever that answers says nothing about the program
        due_ = now + rests[which() ? 0 : misses < 2 ? misses : 2];
        char line[160]; snprintf(line, sizeof line, "gearbox %04X: %s", did_, why);
        if (!misses) log_.line(line);
        if (++misses < kMissesMax) return;
        if (!which()) giveUp("the gearbox does not answer");
        else noProgram();
    }
    void refused(long long now, const char* why) {
        char line[160]; snprintf(line, sizeof line, "gearbox %04X: %s", did_, why);
        log_.line(line);
        due_ = now + kRefusedMs;
        if (++refusals_[which()] < kRefusalsMax) return;
        if (!which()) giveUp("refused three times");
        else noProgram();
    }
    void noProgram() {
        refusals_[1] = kRefusalsMax;                  // also for the process this one becomes
        log_.line("the shift program is not asked for any more: no letter with the lever in the M/S gate");
    }
    void answer(const dash::Answer& a, long long now) {
        if (!open_) return;                            // one that came too late
        char why[96];
        if (a.kind == dash::Answer::kHuRefusal) {
            if (a.nrc == 0x78) { deadline_ = sentMs_ + kPendingMs; return; }
            close();
            snprintf(why, sizeof why, "the head unit says NRC %02X %s", a.nrc, dash::nrcName(a.nrc));
            if (a.nrc == 0x21 || a.nrc == 0x25) missed(now, why); else refused(now, why);
            return;
        }
        if (a.kind != dash::Answer::kReply || a.unit != unsigned(kGearboxUnit)) return;
        unsigned nrc = 0;
        const dash::Outcome o = dash::classify(0x22, a.uds, nrc);
        if (o == dash::kPending) { deadline_ = sentMs_ + kPendingMs; return; }
        const int value = o == dash::kPositive ? leverValue(did_, a.uds) : -1;
        if (o == dash::kMalformed || (o == dash::kPositive && value == -1)) return;     // not to this request
        close();
        if (o == dash::kNegative) {
            snprintf(why, sizeof why, "refused, NRC %02X %s", nrc, dash::nrcName(nrc));
            if (nrc == 0x21) missed(now, why); else refused(now, why);
            return;
        }
        std::string raw; char b[24];
        for (size_t i = 3; i < a.uds.size() && i < 19; ++i) { snprintf(b, sizeof b, " %02X", a.uds[i]); raw += b; }
        const int w = which();
        if (raw != said_[w]) {                         // as it came, changes only
            said_[w] = raw;
            snprintf(b, sizeof b, "gearbox %04X:", did_); log_.line((b + raw).c_str());
        }
        if (value == -2) { refused(now, "an answer of another length, ignored"); return; }
        misses_[w] = refusals_[w] = 0; ++reads_;
        if (w) { v_.program = value; v_.programMs = now; } else { v_.lever = value; v_.leverMs = now; }
        // just put into the gate: S and M are told apart by the program only
        const bool soon = !w && value >= 4 && value <= 6 && (v_.program < 0 || now - v_.programMs > kProgramFreshMs - kEveryMs);
        due_ = now + (soon ? int(kProgramSoonMs) : int(kEveryMs));
    }

    dash::Link& link_;
    TunnelLock& lock_;
    Log& log_;
    LeverCarry carry_;
    Leave leave_;
    bool started_, ready_, held_, sending_, open_, over_, busySaid_;
    unsigned did_;
    long long startMs_, sentMs_, deadline_, due_;
    int misses_[2], refusals_[2];      // of the lever and the program
    unsigned reads_, requests_;
    std::string said_[2];
    Lever v_;
};

}
#endif
