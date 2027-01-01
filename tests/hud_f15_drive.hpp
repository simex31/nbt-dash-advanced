// SPDX-License-Identifier: GPL-3.0-only
// A drive in the owner's F15, as the service saw it, and every command that goes to the cluster meanwhile. tests/
// hud-f15-0.7.3.txt holds what release 0.7.3 (e0f18fa) sent in it: this header was compiled against that release's own
// hud.hpp to write the file. test_hud.cpp compares: later versions have to send this car the same bytes in the same order.
//
// The cluster answers as that car's did: shapes and the bar sent as a Start get error 04 (2026-12-28), everything else is
// confirmed. Its function list and the refusal of area 17 come from the car's start logs of 2026-12-17.
#ifndef TESTS_HUD_F15_DRIVE_HPP
#define TESTS_HUD_F15_DRIVE_HPP

#include "apps/nbt-hud/hud.hpp"
#include <stdio.h>
#include <string>
#include <vector>

namespace f15 {

struct Quiet : hud::Log { void line(const char*) {} };

inline hud::In reply(const hud::Out& c, uint8_t op) {
    hud::In m;
    m.src = c.dst; m.dst = 0x2033; m.fblock = c.fblock; m.inst = c.inst; m.fkt = c.fkt; m.op = op;
    return m;
}
// false: this car says nothing to it
inline bool answer(const hud::Out& c, hud::In& m) {
    if (c.fblock != 0x82) return false;
    if (c.fkt == 0x000) {
        static const uint8_t list[] = {0x00, 0x32, 0x00, 0x20, 0x22, 0x03, 0x20, 0x62, 0x0E, 0x20, 0xF2, 0x10, 0x21, 0x22,
            0x15, 0x21, 0x62, 0x18, 0x21, 0xA2, 0x1B, 0x22, 0x12, 0x26, 0x22, 0x82, 0x29, 0x22, 0xA2, 0x2B, 0x22, 0xC2,
            0x47, 0x24, 0x83, 0x00, 0x30, 0x1C, 0x00, 0xC0, 0x70};
        m = reply(c, 0xC); m.data.assign(list, list + sizeof list);
        return true;
    }
    if (c.fkt == 0xC01) return false;                                  // not seen from this car yet
    if (c.op == 0) { m = reply(c, 0xF); m.data.assign(1, 0x04); return true; }
    m = reply(c, 0xD);
    m.data.assign(c.data.begin(), c.data.begin() + (c.fkt == 0x21D ? 4 : 2));
    if (c.fkt == 0xC04 && c.data[1] == 0x15) { hud::put16(m.data, 286); hud::put16(m.data, 150); }
    else if (c.fkt == 0xC04) { m.op = 0x9; m.data.push_back(0x05); }
    return true;
}
inline bool question(const hud::Out& c) { return c.fblock == 0x82 && (c.fkt == 0x000 || c.fkt == 0xC01 || c.fkt == 0xC04); }

struct Wire : hud::Sink {
    std::vector<hud::Out> v;
    void send(const hud::Out& m) { v.push_back(m); }
};
// function, operation and data; where it goes only when that is not the usual 0101 82/00 on transmission type 0
inline std::string text(const hud::Out& c) {
    char b[64];
    std::string s;
    if (c.dst != 0x0101 || c.fblock != 0x82 || c.inst || c.tx || c.varTag != 1) {
        snprintf(b, sizeof b, "%04X/%02X/%02X/%u/%u ", c.dst, c.fblock, c.inst, unsigned(c.tx), unsigned(c.varTag));
        s = b;
    }
    snprintf(b, sizeof b, "%03X %X ", c.fkt, c.op);
    s += b;
    for (size_t i = 0; i < c.data.size(); ++i) { snprintf(b, sizeof b, "%02X", c.data[i]); s += b; }
    return s;
}

// design: 0, 'A', 'B' or 'C' (Sport was changed on purpose in 0.8.0). ready: how the app is told which cluster it has
inline std::vector<std::string> drive(char design, bool barAck, void (*ready)(hud::App&)) {
    Quiet log; Wire wire;
    hud::Options o; o.draw = true; o.gear = design; o.barAck = barAck;
    hud::App a(o, wire, log);
    if (ready) ready(a);
    hud::World w; w.linkUp = true;
    size_t seen = 0;
    for (long long t = 0; t < 52000; t += 20) {
        // everything changes half a second away from the fields' refresh every 3 s, so that a start 20 or 40 ms later
        // changes nothing in the order
        static const int rpms[] = {690, 690, 1480, 2210, 3050, 1210, 810, 4990};
        static const int gears[] = {3, 5, 5, 6, 7, 8, 8, 9};
        const int at = int((t + 500) / 1500 % 8);
        w.gear = gears[at];
        w.driveMode = t < 9500 ? 0 : t < 23500 ? 3 : 4;
        w.navActive = t >= 30500 && t < 36000;                          // a route of the phone's that draws nothing
        w.stop = t >= 50500;
        if (t % 100 == 0) {
            hud::In m;
            m.src = 0x3002; m.dst = 0x200C; m.fblock = 5; m.inst = 0; m.fkt = 0xCD0; m.op = 0xC;
            m.data.push_back(uint8_t(rpms[at] * 4 >> 8)); m.data.push_back(uint8_t(rpms[at] * 4));
            a.take(m, t);
        }
        if (t == 42000) a.setDraw(false);
        if (t == 44000) a.setDraw(true);
        a.step(w, t);
        for (; seen < wire.v.size(); ++seen) { hud::In m; if (answer(wire.v[seen], m)) a.take(m, t + 5); }
    }
    std::vector<std::string> out;
    for (size_t i = 0; i < wire.v.size(); ++i) if (!question(wire.v[i])) out.push_back(text(wire.v[i]));
    return out;
}

enum { kDrives = 8 };
inline char designOf(int i) { return "\0ABC"[i / 2]; }
inline bool barAckOf(int i) { return i % 2 != 0; }

}
#endif
