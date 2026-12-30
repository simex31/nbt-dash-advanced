// SPDX-License-Identifier: GPL-3.0-only
// HUD settings > Navigation log: does the head unit's navigation send the map's speed limit over MOST? It only listens.
// A limit is a value that stays for seconds and then takes another one, so each byte of a message is followed by itself
// and logged once it has held for a while: speeds, counters and positions on the move never do.
//
// What it leaves out, as the log is made to be sent to somebody: the navigation's messages may hold where the car is and
// street names. A message of up to three bytes is shown whole (too short for a place). Of one up to kShort long only
// bytes that could be a limit or a code (shows()): now and then one byte of a place is among them, which says nothing
// without the others. Of a longer one, up to kBytes, the first line has only the length, and later the bytes that
// changed and held, by the same rule; what stands in a text is not shown (UTF-16 too). Of text and of a
// still longer message only the length; of every block other than follows()' only that a function was heard.
//
// The first drive with it (F15, 2026-12-30) found no limit in the car's block nor in messages of up to 12 bytes. The
// navigation's device sends longer ones, 52/00 243 (13 bytes) and 27B (31), and a block of its own, CD/01.
#ifndef APPS_NBT_HUD_NAV_LOG_HPP
#define APPS_NBT_HUD_NAV_LOG_HPP

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <time.h>

namespace hud {

struct Heard {                     // a message, cut: a plain struct, so the callback thread's ring allocates nothing
    enum { kBytes = 48 };
    uint16_t src, dst, fkt;
    uint8_t fblock, inst, op;
    uint32_t len;                  // the whole message's
    uint8_t data[kBytes];
};

template <class LogT> class NavLogOf {
public:
    enum { kKinds = 320, kFollowed = 128, kHoldMs = 1500, kLinesPerByte = 40, kEveryMs = 60000,
           kShort = 12,              // a message up to here is shown when first heard
           kLengths = 8,             // so many lengths of one function are kinds of their own (a text has many)
           kLinesPerLongByte = 15 }; // of a longer one: there are many bytes, and the log holds 128 KB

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
        bool others = false;             // one of too many lengths: they share a kind, which is not followed
        Kind* k = find(m, others);
        if (!k) {
            if (n_ == kKinds) { ++left_; return; }
            k = &kinds_[n_++];
            k->fkt = m.fkt; k->fblock = m.fblock; k->inst = m.inst; k->op = m.op; k->len = others ? kOthers : length(m); k->count = 0; k->follow = -1;
            const bool follow = !others && follows(m.fblock) && m.len && m.len <= unsigned(Heard::kBytes) && (m.len > unsigned(kShort) || !text(m));
            if (follow && follows_ == kFollowed) ++unfollowed_;
            if (follow && follows_ < kFollowed) {
                k->follow = follows_;
                Follow& f = follow_[follows_++];
                memset(&f, 0, sizeof f);
                f.len = m.len;
                for (unsigned i = 0; i < m.len; ++i) { f.now[i] = f.said[i] = m.data[i]; f.since[i] = now; }
                if (m.len > unsigned(kShort)) findText(f, now, true, f.letters);
            }
            std::string bytes;
            for (unsigned i = 0; k->follow >= 0 && m.len <= unsigned(kShort) && i < m.len; ++i) bytes += " " + show(m.data[i], m.len);
            char line[160];
            snprintf(line, sizeof line, "%02X/%02X %03X op %X heard: from %04X to %04X, %u bytes%s%s%s", m.fblock, m.inst, m.fkt,
                     m.op, m.src, m.dst, unsigned(m.len), bytes.empty() ? "" : ":", bytes.c_str(),
                     others ? " (many lengths: no more of them)" : "");
            log_.line(line);
        }
        ++k->count;
        if (k->follow < 0) return;
        Follow& f = follow_[k->follow];
        // the last ones may have held long enough until this very message: all of them before any is replaced, as a text is
        // known by its neighbours
        for (unsigned i = 0; i < f.len; ++i) if (m.data[i] != f.now[i]) settle(*k, f, i, now);
        for (unsigned i = 0; i < f.len; ++i) if (m.data[i] != f.now[i]) { f.now[i] = m.data[i]; f.since[i] = now; }
        f.text = m.len <= unsigned(kShort) && text(m);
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

    // the navigation's block, the car's, and the second one the navigation's device sends
    static bool follows(uint8_t fblock) { return fblock == 0x52 || fblock == 0x05 || fblock == 0xCD; }

private:
    struct Kind { uint16_t fkt; uint8_t fblock, inst, op; uint32_t len; int follow; unsigned count; };
    struct Follow { unsigned len; bool text; bool letters[Heard::kBytes];   // letters: said[] stood in a text
                    uint8_t now[Heard::kBytes], said[Heard::kBytes]; long long since[Heard::kBytes]; unsigned lines[Heard::kBytes]; };

    static const uint32_t kOthers = 0xFFFFFFFFu;
    static uint32_t length(const Heard& m) { return m.len > unsigned(Heard::kBytes) ? unsigned(Heard::kBytes) + 1 : m.len; }
    void forget() { n_ = follows_ = 0; unfollowed_ = 0; messages_ = left_ = 0; summedMs_ = 0; }
    // a followed function in another length is another form of it, not to be compared: a kind of its own
    Kind* find(const Heard& m, bool& others) {
        Kind* rest = 0;
        int lengths = 0;
        for (int i = 0; i < n_; ++i) {
            Kind& k = kinds_[i];
            if (k.fkt != m.fkt || k.fblock != m.fblock || k.inst != m.inst || k.op != m.op) continue;
            if (k.len == length(m) || !follows(m.fblock)) return &k;
            if (k.len == kOthers) rest = &k; else ++lengths;
        }
        others = lengths >= kLengths;
        return others ? rest : 0;
    }
    static bool letter(uint8_t c) { return c == ' ' || (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
    // what stands between a name's letters: Latin-1's accented ones, and - . / '
    static bool between(uint8_t c) { return (c >= 0xC0 && c <= 0xFC && c != 0xD7 && c != 0xF7) || c == '-' || c == '.' || c == '/' || c == '\''; }
    // which bytes of a longer message stand in a text: four letters in a row (an accented one in UTF-8 counts as two), or
    // three with a zero between them (UTF-16); one of them may be a between(). Only bytes that hold count: a place on the move beside a limit reads as
    // letters now and then, and must not hide it
    static void findText(const Follow& f, long long now, bool all, bool (&in)[Heard::kBytes]) {
        bool good[Heard::kBytes], wide[Heard::kBytes], zero[Heard::kBytes];
        for (unsigned i = 0; i < f.len; ++i) {
            const bool held = all || now - f.since[i] >= kHoldMs;
            const uint8_t c = f.now[i];
            const bool first = c >= 0xC3 && c <= 0xC5 && i + 1 < f.len && f.now[i + 1] >= 0x80 && f.now[i + 1] <= 0xBF;
            const bool second = i && f.now[i - 1] >= 0xC3 && f.now[i - 1] <= 0xC5 && c >= 0x80 && c <= 0xBF;
            in[i] = false; good[i] = held && (letter(c) || first || second); wide[i] = good[i] || (held && between(c)); zero[i] = held && !c;
        }
        for (unsigned i = 0; i < f.len; ++i) {
            if (i + 3 < f.len && wide[i] && wide[i + 1] && wide[i + 2] && wide[i + 3] && good[i] + good[i + 1] + good[i + 2] + good[i + 3] >= 3)
                in[i] = in[i + 1] = in[i + 2] = in[i + 3] = true;
            if (i + 4 < f.len && wide[i] && zero[i + 1] && wide[i + 2] && zero[i + 3] && wide[i + 4] && good[i] + good[i + 2] + good[i + 4] >= 2)
                in[i] = in[i + 2] = in[i + 4] = true;
        }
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
        bool text[Heard::kBytes] = {false};
        if (f.len > unsigned(kShort)) findText(f, now, false, text);
        const std::string a = f.letters[i] ? ".." : show(before, f.len), b = text[i] ? ".." : show(f.now[i], f.len);
        f.letters[i] = text[i];
        const unsigned most = f.len > unsigned(kShort) ? kLinesPerLongByte : kLinesPerByte;
        if (a == b || f.lines[i] >= most) return;
        char line[128];
        snprintf(line, sizeof line, "%02X/%02X %03X op %X byte %u: %s -> %s%s", k.fblock, k.inst, k.fkt, k.op, i, a.c_str(), b.c_str(),
                 ++f.lines[i] == most ? " (changes often: no more of it)" : "");
        log_.line(line);
    }
    void summary(long long now) {
        unsigned nav = 0;
        for (int i = 0; i < n_; ++i) if (kinds_[i].fblock == 0x52) nav += kinds_[i].count;
        // the head unit's clock, to find a sign's time of day in the log; only to be read, as it jumps
        char line[240], clock[16] = "";
        const time_t t = time(0);
        if (const struct tm* const c = localtime(&t)) strftime(clock, sizeof clock, "%H:%M:%S", c);
        snprintf(line, sizeof line, "navigation log: %u messages in %lld s, %u of them the navigation's (52); %d functions, %u not kept, %u without room to follow; clock %s",
                 messages_, (now - summedMs_) / 1000, nav, n_, left_, unfollowed_, clock);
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
    unsigned messages_, left_, unfollowed_;
    long long summedMs_;
};

}
#endif
