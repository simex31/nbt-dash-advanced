// SPDX-License-Identifier: GPL-3.0-only
// The Sport HUD layout (design D): an M-style bent rev band with scale numbers, large gear, divider line and "SPORT"
// label inside the arrow's drawing area of 207 x 152 (gear.hpp). While Sport is active, BMW's distance bar and texts
// are hidden/emptied so the whole drawing area is clear.
//
// Colours (nbt-aacp PR 462 on 6WA-full colour HUD):
//   0x0D  track background (grey by day, dark at night)
//   0x02  active rpm band (orange by day and at night)
//   0x04  rail, ticks, scale digits, gear, divider and label (white by day, orange at night)
#ifndef APPS_NBT_HUD_SPORT_HPP
#define APPS_NBT_HUD_SPORT_HPP

#include <math.h>
#include <stdint.h>
#include <vector>
#include "apps/nbt-hud/gear.hpp"

namespace hud {

enum {
    kSportSteps = 20,          // discrete fill steps along the rev band
    kSportTrackColour = 0x0D,  // unlit rev band
    kSportFillColour = 0x02,   // lit rev band (orange)
    kSportInkColour = 0x04,    // rail, digits, gear, divider, label
    // hockey-stick geometry inside 207 x 152: diagonal leg from (x0, y0) to bend (xb, yt), then horizontal to (x1, yt)
    kSportX0 = 14, kSportY0 = 56,
    kSportXb = 52, kSportYt = 18,
    kSportScaleX1 = 60,        // x of tick & digit '1', cleanly clear of the diagonal leg
    kSportX1 = 196,
    kSportThick = 12,
    kSportRailGap = 3,
    kSportRailThick = 2,
    kSportTick = 5
};

struct ColouredShape {
    uint8_t colour;
    Shape shape;
};

// active fill steps (0..kSportSteps) with hysteresis so a steady engine does not flicker between two steps
inline int sportLit(int rpm, int maxRpm, int was) {
    if (rpm < 0) rpm = 0;
    if (rpm > maxRpm) rpm = maxRpm;
    const int lit = (rpm * kSportSteps * 2 + maxRpm) / (2 * maxRpm);
    const int at = rpm * kSportSteps * 10;
    if (lit == was + 1 && was >= 0 && at < (was * 10 + 6) * maxRpm) return was;
    if (lit == was - 1 && at > (was * 10 - 6) * maxRpm) return was;
    return lit;
}

inline void sportPt(Shape& s, int x, int y) {
    const Point p = {x, y};
    if (s.empty() || s.back().x != p.x || s.back().y != p.y) s.push_back(p);
}

// fraction t in [0, 1] along the hockey-stick rev band: [0, 1/maxK] climbs the diagonal leg, [1/maxK, 1] runs right
inline void sportBandEdge(double t, int maxK, int& topX, int& topY, int& botX, int& botY) {
    const double bend = 1.0 / double(maxK > 1 ? maxK : 6);
    if (t <= bend) {
        const double u = t / bend;
        // diagonal leg from (kSportX0, kSportY0) to (kSportXb, kSportYt), perpendicular offset (+9, +9)
        topX = int(floor(kSportX0 + (kSportXb - kSportX0) * u + 0.5));
        topY = int(floor(kSportY0 + (kSportYt - kSportY0) * u + 0.5));
        botX = topX + 9;
        botY = topY + 9;
    } else {
        const double u = (t - bend) / (1.0 - bend);
        topX = int(floor(kSportScaleX1 + (kSportX1 - kSportScaleX1) * u + 0.5));
        topY = kSportYt;
        botX = topX;
        botY = kSportYt + kSportThick;
    }
}

// filled ribbon along the hockey stick from t = 0 to t = frac
inline Shape sportRibbon(double frac, int maxK) {
    Shape s;
    if (frac <= 0.0) return s;
    if (frac > 1.0) frac = 1.0;
    const double bend = 1.0 / double(maxK > 1 ? maxK : 6);
    int tx0, ty0, bx0, by0, tx1, ty1, bx1, by1;
    sportBandEdge(0.0, maxK, tx0, ty0, bx0, by0);
    sportBandEdge(frac, maxK, tx1, ty1, bx1, by1);
    if (frac <= bend) {
        sportPt(s, tx0, ty0); sportPt(s, tx1, ty1);
        sportPt(s, bx1, by1); sportPt(s, bx0, by0);
    } else {
        // top edge: start -> bend -> end; bottom edge: end -> inner bend -> start
        sportPt(s, tx0, ty0);
        sportPt(s, kSportXb, kSportYt);
        sportPt(s, tx1, ty1);
        sportPt(s, bx1, by1);
        sportPt(s, kSportXb + 5, kSportYt + kSportThick);
        sportPt(s, bx0, by0);
    }
    return s;
}

// top border rail with downward ticks at each thousand (0..maxK), drawn as one comb polygon
inline Shape sportRail(int maxK) {
    Shape s;
    const int rx0 = kSportX0 - 4, ry0 = kSportY0 - 4;
    const int rxb = kSportXb - 3, ryt = kSportYt - kSportRailGap - kSportRailThick;
    const int rx1 = kSportX1 + 2;
    const int ryBot = ryt + kSportRailThick;
    // outer edge from bottom-left up to bend and across to right end
    sportPt(s, rx0, ry0);
    sportPt(s, rxb, ryt);
    sportPt(s, rx1, ryt);
    // inner edge returning left with ticks evenly spaced at maxK down to 1
    for (int k = maxK; k >= 1; --k) {
        const double u = double(k - 1) / double(maxK - 1);
        const int x = int(floor(kSportScaleX1 + (kSportX1 - kSportScaleX1) * u + 0.5));
        sportPt(s, x + 2, ryBot);
        sportPt(s, x, ryBot + kSportTick);
        sportPt(s, x - 2, ryBot);
    }
    sportPt(s, rxb + 1, ryBot);
    sportPt(s, rx0 + 2, ry0 + 2);
    return s;
}

// BMW CDS driving.mode integer mapping: 2 Comfort, 3 Basic, 4 Sport, 5 Sport+, 6 Race, 7 EcoPro, 8 EcoPro+, 9 Comfort+
// Returns 0 when not known (no static fallback label).
inline const char* driveModeLabel(int mode) {
    switch (mode) {
        case 2: return "COMFORT";
        case 3: return "BASIC";
        case 4: return "SPORT";
        case 5: return "SPORT+";
        case 6: return "RACE";
        case 7: return "ECO PRO";
        case 8: return "ECO PRO+";
        case 9: return "COMFORT+";
        default: return 0;
    }
}

// compact single-polygon glyphs in a 10 x 12 box (slit on closed loops so each digit/letter is 1 polygon)
inline Shape sportGlyph(char c, int x, int y, int w = 10, int h = 12) {
    static const signed char g0[] = {0,0, 10,0, 10,12, 0,12, 0,2, 2,2, 2,10, 8,10, 8,2, 0,2, -1};
    static const signed char g1[] = {4,0, 7,0, 7,12, 4,12, 4,3, 1,4, 1,2, -1};
    static const signed char g2[] = {0,0, 10,0, 10,7, 2,7, 2,10, 10,10, 10,12, 0,12, 0,5, 8,5, 8,2, 0,2, -1};
    static const signed char g3[] = {0,0, 10,0, 10,12, 0,12, 0,10, 8,10, 8,7, 2,7, 2,5, 8,5, 8,2, 0,2, -1};
    static const signed char g4[] = {0,0, 2,0, 2,5, 8,5, 8,0, 10,0, 10,12, 8,12, 8,7, 0,7, -1};
    static const signed char g5[] = {10,0, 0,0, 0,7, 8,7, 8,10, 0,10, 0,12, 10,12, 10,5, 2,5, 2,2, 10,2, -1};
    static const signed char g6[] = {10,0, 0,0, 0,12, 10,12, 10,5, 2,5, 2,7, 8,7, 8,10, 2,10, 2,2, 10,2, -1};
    static const signed char g7[] = {0,0, 10,0, 10,2, 5,12, 2,12, 7,2, 0,2, -1};
    static const signed char g8[] = {0,0, 10,0, 10,12, 0,12, 0,6, 2,6, 2,10, 8,10, 8,7, 2,7, 2,5, 8,5, 8,2, 2,2, 2,6, 0,6, -1};
    static const signed char gA[] = {0,0, 10,0, 10,12, 8,12, 8,7, 2,7, 2,12, 0,12, 0,2, 2,2, 2,5, 8,5, 8,2, 0,2, -1};
    static const signed char gB[] = {0,0, 9,0, 10,2, 10,5, 8,6, 10,7, 10,10, 9,12, 0,12, 0,6, 2,6, 2,10, 8,10, 8,7, 2,7, 2,5, 8,5, 8,2, 2,2, 2,6, 0,6, -1};
    static const signed char gC[] = {10,0, 0,0, 0,12, 10,12, 10,10, 2,10, 2,2, 10,2, -1};
    static const signed char gE[] = {10,0, 0,0, 0,12, 10,12, 10,10, 2,10, 2,7, 8,7, 8,5, 2,5, 2,2, 10,2, -1};
    static const signed char gF[] = {10,0, 0,0, 0,12, 2,12, 2,7, 8,7, 8,5, 2,5, 2,2, 10,2, -1};
    static const signed char gI[] = {2,0, 8,0, 8,2, 6,2, 6,10, 8,10, 8,12, 2,12, 2,10, 4,10, 4,2, 2,2, -1};
    static const signed char gM[] = {0,12, 0,0, 2,0, 5,5, 8,0, 10,0, 10,12, 8,12, 8,4, 5,9, 2,4, 2,12, -1};
    static const signed char gS[] = {10,0, 0,0, 0,7, 8,7, 8,10, 0,10, 0,12, 10,12, 10,5, 2,5, 2,2, 10,2, -1};
    static const signed char gP[] = {0,0, 10,0, 10,7, 2,7, 2,12, 0,12, 0,2, 2,2, 2,5, 8,5, 8,2, 0,2, -1};
    static const signed char gO[] = {0,0, 10,0, 10,12, 0,12, 0,2, 2,2, 2,10, 8,10, 8,2, 0,2, -1};
    static const signed char gR[] = {0,0, 10,0, 10,7, 6,7, 10,12, 7,12, 4,7, 2,7, 2,12, 0,12, 0,2, 2,2, 2,5, 8,5, 8,2, 0,2, -1};
    static const signed char gT[] = {0,0, 10,0, 10,2, 6,2, 6,12, 4,12, 4,2, 0,2, -1};
    static const signed char gPlus[] = {4,2, 6,2, 6,5, 9,5, 9,7, 6,7, 6,10, 4,10, 4,7, 1,7, 1,5, 4,5, -1};
    const signed char* p = 0;
    if (c == '0') p = g0; else if (c == '1') p = g1; else if (c == '2') p = g2; else if (c == '3') p = g3;
    else if (c == '4') p = g4; else if (c == '5') p = g5; else if (c == '6') p = g6; else if (c == '7') p = g7;
    else if (c == '8') p = g8; else if (c == 'A') p = gA; else if (c == 'B') p = gB; else if (c == 'C') p = gC;
    else if (c == 'E') p = gE; else if (c == 'F') p = gF; else if (c == 'I') p = gI; else if (c == 'M') p = gM;
    else if (c == 'S') p = gS; else if (c == 'P') p = gP; else if (c == 'O') p = gO; else if (c == 'R') p = gR;
    else if (c == 'T') p = gT; else if (c == '+') p = gPlus;
    Shape s;
    for (; p && *p >= 0; p += 2) sportPt(s, x + (p[0] * w + 5) / 10, y + (p[1] * h + 6) / 12);
    return s;
}

inline void pushColoured(std::vector<ColouredShape>& out, uint8_t colour, const Shape& shape) {
    if (shape.size() < 3) return;
    ColouredShape cs;
    cs.colour = colour;
    cs.shape = shape;
    out.push_back(cs);
}

// the whole Sport HUD drawing, ordered by colour so style changes are minimal (3 calls)
inline std::vector<ColouredShape> sportShapes(int lit, int maxRpm, char gear, int driveMode = 0) {
    const int maxK = maxRpm >= 7500 ? 8 : maxRpm >= 6500 ? 7 : 6;
    std::vector<ColouredShape> out;
    // 1. unlit background track
    pushColoured(out, kSportTrackColour, sportRibbon(1.0, maxK));
    // 2. active rpm fill
    if (lit > 0) pushColoured(out, kSportFillColour, sportRibbon(double(lit) / double(kSportSteps), maxK));
    // 3. top border rail + ticks
    pushColoured(out, kSportInkColour, sportRail(maxK));
    // 4. scale digits 0..maxK evenly aligned under the rail ticks
    const int dw = maxK >= 8 ? 8 : 9, dh = 10;
    pushColoured(out, kSportInkColour, sportGlyph('0', kSportX0 + 8, kSportY0 + 12, dw, dh));
    for (int k = 1; k <= maxK; ++k) {
        const double u = double(k - 1) / double(maxK - 1);
        const int x = int(floor(kSportScaleX1 + (kSportX1 - kSportScaleX1) * u + 0.5)) - dw / 2;
        pushColoured(out, kSportInkColour, sportGlyph(char('0' + k), x, kSportYt + kSportThick + 6, dw, dh));
    }
    // 5. large gear centred below the horizontal part of the band
    const int midX = (kSportScaleX1 + kSportX1) / 2;
    const int gearPct = 55;
    const int gw = 40 * gearPct / 100;
    const std::vector<Shape> gs = gearShapes(gear, midX - gw / 2, 54, gearPct);
    for (size_t i = 0; i < gs.size(); ++i) pushColoured(out, kSportInkColour, gs[i]);
    // 6. horizontal divider and live driving mode label (only when driving.mode is known; no static text)
    const char* const label = driveModeLabel(driveMode);
    if (label && label[0]) {
        Shape div;
        sportPt(div, midX - 52, 106); sportPt(div, midX + 52, 106);
        sportPt(div, midX + 52, 108); sportPt(div, midX - 52, 108);
        pushColoured(out, kSportInkColour, div);
        int len = 0;
        while (label[len]) ++len;
        const int lw = 10, lh = 12, gap = 3, total = len * lw + (len - 1) * gap;
        for (int i = 0; i < len; ++i)
            pushColoured(out, kSportInkColour, sportGlyph(label[i], midX - total / 2 + i * (lw + gap), 114, lw, lh));
    }
    return out;
}

}
#endif
