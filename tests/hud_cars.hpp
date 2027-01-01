// SPDX-License-Identifier: GPL-3.0-only
// Pretend cars for nbt-hud's tests: an engine, and each kind of instrument cluster as it answers nbt-hud's questions and
// commands. The owner's F15 answers as its logs of 2026-12-17 show; the others as their owners' logs are described in
// nbt-aacp's cluster_detect.hpp and nbt_cluster.cpp. What a car's log does not say is made up here, and only here.
#ifndef TESTS_HUD_CARS_HPP
#define TESTS_HUD_CARS_HPP

#include "apps/nbt-hud/hud.hpp"
#include "tests/hud_f15_drive.hpp"
#include <set>
#include <stdio.h>
#include <string>
#include <vector>

namespace cars {

struct Lines : hud::Log {
    std::vector<std::string> v;
    void line(const char* t) { v.push_back(t); }
    unsigned count(const char* part) const {
        unsigned n = 0;
        for (size_t i = 0; i < v.size(); ++i) if (v[i].find(part) != std::string::npos) ++n;
        return n;
    }
    bool has(const char* part) const { return count(part) != 0; }
};

struct Kombi {
    uint16_t address;
    bool otherAnswers;             // another instrument at 0101 says "no such block"
    unsigned start;                // the function list's last range begins here
    int w17, h17;                  // area 17 on 82/00, 0: refused
    uint8_t refusal17;             // with an ErrorAck or an Error
    unsigned refusals17;           // refused so often before the size comes
    bool hudTerminal; int w17hud, h17hud;    // 82/02 and its own area 17
    int planeW, planeH, otherW, otherH;      // its areas 1F and 20
    unsigned refusals15; bool wide;          // area 15: refused so often, then 286 x 150 or never
    int state;                     // the state word C01, -1: no answer
    bool noType0;                  // error 41 to every command on transmission type 0
    bool startsTaken;              // takes the bar and the shapes without confirmation
    std::set<unsigned> refuses;    // these areas
    long long silentUntil;
    int ms0, ms4;                  // how long an answer takes on transmission types 0 and 4

    Kombi() : address(0x0101), otherAnswers(false), start(0xC00), w17(0), h17(0), refusal17(hud::kOpErrorAck), refusals17(0),
              hudTerminal(false), w17hud(0), h17hud(0), planeW(176), planeH(116), otherW(176), otherH(116), refusals15(0), wide(true),
              state(-1), noType0(false), startsTaken(false), silentUntil(0), ms0(70), ms4(3220) {}
};

// the owner's F15
inline Kombi ownF15() { return Kombi(); }
inline Kombi extended(bool hud) {
    Kombi k; k.start = hud ? 0xC01 : 0xC03; k.refusal17 = hud::kOpError; k.wide = false; k.state = hud ? 0x5C78 : 0x1C78;
    return k;
}
inline Kombi wb(bool hud) {
    Kombi k; k.start = 0xC01; k.w17 = 309; k.h17 = 330; k.wide = false; k.state = hud ? 0x5C79 : 0x1C79;
    k.hudTerminal = hud; k.w17hud = 300; k.h17hud = 200;
    return k;
}
// the 2014 F15 made for China
inline Kombi china() { Kombi k; k.refuses.insert(0x10); k.refuses.insert(0x0D); k.refuses.insert(0x13); k.wide = false; k.refusals15 = 99; return k; }

class Car : public hud::Sink {
public:
    Kombi kombi;
    hud::World world;
    std::vector<hud::Out> sent;
    std::vector<long long> sentAt;
    long long now;
    int rpm;                       // 0: the engine is off and says nothing
    unsigned asked15, asked17;
    bool slowBus;                  // one command every 20 ms, as main.cpp's sender; the others wait and can be given up
    unsigned most;                 // so many waited at once
    bool twice;                    // every answer also reaches a second receiver, as nbt_cluster's log of an F31 shows
    int badLists;                  // so many function lists come empty, -1: every one unknown

    explicit Car(const Kombi& k) : kombi(k), now(0), rpm(810), asked15(0), asked17(0), slowBus(false), most(0), twice(false), badLists(0), seen_(0) { world.linkUp = true; }
    void send(const hud::Out& m) { sent.push_back(m); sentAt.push_back(now); }
    unsigned waiting() { return slowBus ? unsigned(sent.size() - seen_) : 0; }
    unsigned drop() { const unsigned n = waiting(); sent.resize(sent.size() - n); sentAt.resize(sent.size()); return n; }

    void drive(hud::App& app, long long ms) {
        for (const long long end = now + ms; now < end; now += 20) {
            if (rpm && now % 100 == 0) app.take(speed(rpm), now);
            app.step(world, now);
            if (waiting() > most) most = waiting();
            for (bool one = true; seen_ < sent.size() && (one || !slowBus); ++seen_, one = false) answer(sent[seen_]);
            for (size_t i = 0; i < due_.size();) {
                if (due_[i].at > now) { ++i; continue; }
                const hud::In m = due_[i].m;
                due_.erase(due_.begin() + i);
                app.take(m, now);
                if (twice) { hud::In copy = m; copy.dst = 0x202B; app.take(copy, now + 3); }
            }
        }
    }
    static hud::In speed(int value) {
        hud::In m;
        m.src = 0x3002; m.dst = 0x200C; m.fblock = hud::kVehicle; m.inst = 0; m.fkt = hud::kEngineSpeed2; m.op = hud::kOpStatus;
        hud::put16(m.data, unsigned(value * 4));
        return m;
    }
    // the cluster tells it by itself
    hud::In state(unsigned word, uint8_t inst = 0) const {
        hud::In m;
        m.src = kombi.address; m.dst = 0x2027; m.fblock = hud::kTerminal; m.inst = inst; m.fkt = hud::kStateWord; m.op = hud::kOpStatus;
        hud::put16(m.data, word);
        return m;
    }
    // somebody else's drawing, carried out
    hud::In foreign(uint16_t fkt, unsigned area, uint8_t inst) const {
        static unsigned item = 0x80;
        hud::In m;
        m.src = kombi.address; m.dst = 0x2027; m.fblock = hud::kTerminal; m.inst = inst; m.fkt = fkt; m.op = hud::kOpResultAck;
        hud::put16(m.data, area); hud::put16(m.data, item++);
        return m;
    }

    bool isQuestion(size_t i) const { return f15::question(sent[i]); }
    unsigned questions() const { unsigned n = 0; for (size_t i = 0; i < sent.size(); ++i) n += isQuestion(i); return n; }
    unsigned commands() const { return unsigned(sent.size()) - questions(); }
    size_t firstCommand() const { for (size_t i = 0; i < sent.size(); ++i) if (!isQuestion(i)) return i; return sent.size(); }
    // the last command of this function for the area, 0 when there is none
    const hud::Out* last(uint16_t fkt, unsigned area) const {
        for (size_t i = sent.size(); i-- > 0;)
            if (sent[i].fblock == hud::kTerminal && sent[i].fkt == fkt && sent[i].data.size() > 1 && sent[i].data[1] == area) return &sent[i];
        return 0;
    }
    bool shown(unsigned area) const { const hud::Out* m = last(0x204, area); return m && m->data[2]; }
    std::string text(unsigned area) const {
        const hud::Out* const m = last(0x210, area);
        std::string s;
        if (!m) return "?";
        if (m->data[2]) return std::string(m->data.begin() + 3, m->data.end() - 1);
        for (size_t i = 4; i + 2 < m->data.size(); i += 2) s += char(m->data[i]);
        return s;
    }
    unsigned count(uint16_t fkt, size_t from = 0) const {
        unsigned n = 0;
        for (size_t i = from; i < sent.size(); ++i) n += sent[i].fblock == hud::kTerminal && sent[i].fkt == fkt;
        return n;
    }

private:
    struct Due { long long at; hud::In m; };
    std::vector<Due> due_;
    size_t seen_;

    void reply(const hud::Out& c, uint8_t op, const std::vector<uint8_t>& data) {
        Due d;
        d.at = now + (c.tx == 4 ? kombi.ms4 : kombi.ms0);
        d.m = f15::reply(c, op); d.m.data = data;
        due_.push_back(d);
    }
    void error(const hud::Out& c, uint8_t op, uint8_t code) {
        std::vector<uint8_t> b;
        if (op == hud::kOpErrorAck) b.assign(c.data.begin(), c.data.begin() + 2);
        b.push_back(code);
        reply(c, op, b);
    }
    void size(const hud::Out& c, int w, int h) {
        std::vector<uint8_t> b(c.data.begin(), c.data.begin() + 2);
        hud::put16(b, unsigned(w)); hud::put16(b, unsigned(h));
        reply(c, hud::kOpResultAck, b);
    }
    void answer(const hud::Out& c) {
        if (c.fblock != hud::kTerminal || now < kombi.silentUntil) return;
        if (c.dst != kombi.address) { if (kombi.otherAnswers && c.dst == 0x0101) error(c, hud::kOpError, hud::kNoSuchBlock); return; }
        if (c.fkt == hud::kFunctionList) {
            std::vector<uint8_t> b;
            if (badLists > 0) { --badLists; reply(c, hud::kOpStatus, b); return; }
            if (badLists < 0) { static const uint8_t odd[] = {0x00, 0x32, 0x00, 0x20, 0x30, 0x00}; reply(c, hud::kOpStatus, std::vector<uint8_t>(odd, odd + 6)); return; }
            // 0 to 003, 200 to 203, and the last range: to C07 when it begins at C00, else to C0A
            const unsigned v[] = {0x003, 0x200, 0x203, kombi.start, kombi.start == 0xC00 ? 0xC07u : 0xC0Au, 0};
            for (int i = 0; i < 6; i += 2) { b.push_back(uint8_t(v[i] >> 4)); b.push_back(uint8_t(v[i] << 4 | v[i + 1] >> 8)); b.push_back(uint8_t(v[i + 1])); }
            hud::In real;
            if (kombi.start == 0xC00 && f15::answer(c, real)) b = real.data;
            reply(c, hud::kOpStatus, b);
            return;
        }
        if (c.inst == 2 && !kombi.hudTerminal) return;
        if (c.fkt == hud::kStateWord) {
            if (kombi.state >= 0) { std::vector<uint8_t> b; hud::put16(b, unsigned(kombi.state)); reply(c, hud::kOpStatus, b); }
            return;
        }
        if (kombi.noType0 && c.tx != 4) { error(c, hud::kOpErrorAck, hud::kNotNow); return; }
        const unsigned area = c.data[1];
        if (c.fkt == hud::kImageGetSize) {
            if (area == hud::kArea6wb) {
                if (c.inst == 2) { size(c, kombi.w17hud, kombi.h17hud); return; }
                if (kombi.w17 && asked17++ >= kombi.refusals17) size(c, kombi.w17, kombi.h17);
                else error(c, kombi.refusal17, 0x05);
            } else if (c.inst == 2) size(c, area == 0x1F ? kombi.planeW : kombi.otherW, area == 0x1F ? kombi.planeH : kombi.otherH);
            else if (area == hud::kAreaWide && asked15++ >= kombi.refusals15 && kombi.wide) size(c, 286, 150);
            else error(c, hud::kOpErrorAck, 0x05);
            return;
        }
        if (c.op == hud::kOpStart) { if (!kombi.startsTaken) error(c, hud::kOpError, 0x04); return; }
        if (kombi.refuses.count(area)) { error(c, hud::kOpErrorAck, 0x05); return; }
        reply(c, hud::kOpResultAck, std::vector<uint8_t>(c.data.begin(), c.data.begin() + (c.fkt == 0x21D ? 4 : 2)));
    }
};

// the type on flash, without a flash
struct Kept : hud::ClusterStore {
    hud::Cluster c; unsigned writes, resets; bool works;
    Kept() : writes(0), resets(0), works(true) {}
    bool save(const hud::Cluster& n, bool other) { if (!works) return false; c = n; ++writes; resets += other; return true; }
};

}
#endif
