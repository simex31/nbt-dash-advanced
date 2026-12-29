// SPDX-License-Identifier: GPL-3.0-only
// HUD settings > Navigation log: does the head unit's navigation send the map's speed limit over MOST? It only listens.
// A limit is a value that stays for seconds and then takes another one, so each byte of a message is followed by itself
// and logged once it has held for a while: speeds, counters and positions on the move never do.
//
// What it leaves out, as the log is made to be sent to somebody: the navigation's messages may hold where the car is and
// street names. A message of up to three bytes is shown whole (too short for a place). Of one up to kBytes long only
// bytes that could be a limit or a code (shows()): now and then one byte of a place is among them, which says nothing
// without the others. Of text and of a longer message only the length; of every block other than the navigation's and the
// car's only that a function was heard.
#ifndef APPS_NBT_HUD_NAV_LOG_HPP
#define APPS_NBT_HUD_NAV_LOG_HPP

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>

namespace hud {

struct Heard {                     // a message, cut: a plain struct, so the callback thread's ring allocates nothing
    enum { kBytes = 12 };
    uint16_t src, dst, fkt;
    uint8_t fblock, inst, op;
    uint32_t len;                  // the whole message's
    uint8_t data[kBytes];
};

template <class LogT> class NavLogOf {
public:
    enum { kKinds = 320, kFollowed = 128, kHoldMs = 1500, kLinesPerByte = 40, kEveryMs = 60000 };

    explicit NavLogOf(LogT& log) : log_(log), on_(false) { forget(); }

    void set(bool on, long long now) {
        if (on == on_) return;
        if (on) forget(); else summary(now);
        on_ = on; summedMs_ = now;
        log_.line(on ? "navigation log: ticked, listening only" : "navigation log: unticked");
    }
    bool on() const { return on_; }

    void take(const Heard& m, long long now) {
        if (!on_) return;
        ++messages_;
        Kind* k = find(m);
        if (!k) {
            if (n_ == kKinds) { ++left_; return; }
            k = &kinds_[n_++];
            k->fkt = m.fkt; k->fblock = m.fblock; k->inst = m.inst; k->op = m.op; k->count = 0; k->follow = -1;
            const bool follow = (m.fblock == 0x52 || m.fblock == 0x05) && m.len && m.len <= unsigned(Heard::kBytes) && !text(m);
            if (follow && follows_ < kFollowed) {
                k->follow = follows_;
                Follow& f = follow_[follows_++];
                memset(&f, 0, sizeof f);
                f.len = m.len;
                for (unsigned i = 0; i < m.len; ++i) { f.now[i] = f.said[i] = m.data[i]; f.since[i] = now; }
            }
            std::string bytes;
            for (unsigned i = 0; k->follow >= 0 && i < m.len; ++i) bytes += " " + show(m.data[i], m.len);
            char line[160];
            snprintf(line, sizeof line, "%02X/%02X %03X op %X heard: from %04X to %04X, %u bytes%s%s", m.fblock, m.inst, m.fkt,
                     m.op, m.src, m.dst, unsigned(m.len), bytes.empty() ? "" : ":", bytes.c_str());
            log_.line(line);
        }
        ++k->count;
        if (k->follow < 0) return;
        Follow& f = follow_[k->follow];
        if (m.len != f.len) return;                 // another form of it: not to be compared
        for (unsigned i = 0; i < f.len; ++i) {
            if (m.data[i] == f.now[i]) continue;
            settle(*k, f, i, now);                  // the last one may have held long enough until this very message
            f.now[i] = m.data[i]; f.since[i] = now;
        }
        f.text = text(m);
    }

    // every 100 ms or so
    void step(long long now) {
        if (!on_) return;
        for (int k = 0; k < n_; ++k)
            if (kinds_[k].follow >= 0)
                for (unsigned i = 0; i < follow_[kinds_[k].follow].len; ++i) settle(kinds_[k], follow_[kinds_[k].follow], i, now);
        if (now - summedMs_ >= kEveryMs) { summary(now); summedMs_ = now; }
    }

    // speed limits in km/h and mph steps of five up to 160, small codes, and "not known"
    static bool shows(uint8_t v) { return v <= 30 || (v <= 160 && v % 5 == 0) || v >= 0xFE; }

private:
    struct Kind { uint16_t fkt; uint8_t fblock, inst, op; int follow; unsigned count; };
    struct Follow { unsigned len; bool text; uint8_t now[Heard::kBytes], said[Heard::kBytes]; long long since[Heard::kBytes]; unsigned lines[Heard::kBytes]; };

    void forget() { n_ = follows_ = 0; messages_ = left_ = 0; summedMs_ = 0; }
    Kind* find(const Heard& m) {
        for (int i = 0; i < n_; ++i)
            if (kinds_[i].fkt == m.fkt && kinds_[i].fblock == m.fblock && kinds_[i].inst == m.inst && kinds_[i].op == m.op) return &kinds_[i];
        return 0;
    }
    // four letters, digits or spaces in a row
    static bool text(const Heard& m) {
        unsigned run = 0;
        for (unsigned i = 0; i < m.len && i < unsigned(Heard::kBytes); ++i) {
            const uint8_t c = m.data[i];
            run = c == ' ' || (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ? run + 1 : 0;
            if (run == 4) return true;
        }
        return false;
    }
    static std::string show(uint8_t v, unsigned len) {
        if (len > 3 && !shows(v)) return "..";
        char b[8]; snprintf(b, sizeof b, "%u", v); return b;
    }
    void settle(Kind& k, Follow& f, unsigned i, long long now) {
        // while it reads as text nothing is said; a limit beside it is, once it does not any more
        if (f.text || f.now[i] == f.said[i] || now - f.since[i] < kHoldMs) return;
        const uint8_t before = f.said[i];
        f.said[i] = f.now[i];
        const std::string a = show(before, f.len), b = show(f.now[i], f.len);
        if (a == b || f.lines[i] >= unsigned(kLinesPerByte)) return;
        char line[128];
        snprintf(line, sizeof line, "%02X/%02X %03X op %X byte %u: %s -> %s%s", k.fblock, k.inst, k.fkt, k.op, i, a.c_str(), b.c_str(),
                 ++f.lines[i] == unsigned(kLinesPerByte) ? " (changes often: no more of it)" : "");
        log_.line(line);
    }
    void summary(long long now) {
        unsigned nav = 0;
        for (int i = 0; i < n_; ++i) if (kinds_[i].fblock == 0x52) nav += kinds_[i].count;
        char line[160];
        snprintf(line, sizeof line, "navigation log: %u messages in %lld s, %u of them the navigation's (52); %d functions, %u not kept", messages_,
                 (now - summedMs_) / 1000, nav, n_, left_);
        log_.line(line);
        for (int i = 0; i < n_; ++i) kinds_[i].count = 0;
        messages_ = left_ = 0;
    }

    LogT& log_;
    bool on_;
    Kind kinds_[kKinds];
    int n_;
    Follow follow_[kFollowed];
    int follows_;
    unsigned messages_, left_;
    long long summedMs_;
};

}
#endif
