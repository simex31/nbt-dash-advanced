// SPDX-License-Identifier: GPL-3.0-only
// The Sport HUD layout (design D): an M-style curved hockey-stick rev band with scale numbers, large gear, divider line
// and live driving mode (driving.mode, no static text) in the arrow's drawing area (gear.hpp).
// While Sport is active, BMW's distance bar and rpm texts are hidden/emptied so the whole drawing area is clear.
//
// Everything stays inside x 24 to 144 and y 0 to 113. The area is 207 x 152, but a HUD shows less of it: an F11's showed x 24 to
// 144, and on an F10 a sign was whole down to y 115 (docs/FINDINGS.md). Until 0.7.3 Sport went from x 10 to 201 and y 13 to 126.
//
// All rev-band and rail pieces are convex quads; all closed-loop digits/letters are split into overlapping simple
// polygons (like gear.hpp, zero self-touching slits) so every shape stays safe on the cluster's polygon rasterizer.
//
// Colours (nbt-aacp PR 462 on 6WA-full colour HUD):
//   0x0D  track background (grey by day, dark at night)
//   0x02  active rpm band (orange by day and at night)
//   0x04  rail, ticks, scale digits, gear, divider and mode label (white by day, orange at night)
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
    kSportInkColour = 0x04,    // rail, ticks, digits, gear, divider, mode label
    // what a HUD shows of the drawing area
    kSeenX0 = 24, kSeenX1 = 144, kSeenY0 = 0, kSeenY1 = 113,
    // hockey-stick geometry inside it: diagonal leg from (x0, y0) to bend (xb, yt), then horizontal to (x1, yt)
    kSportX0 = 28, kSportY0 = 42,
    kSportXb = 52, kSportYt = 10,
    kSportScaleX1 = 57,        // x of tick & digit '1', cleanly clear of the diagonal leg
    kSportX1 = 139,            // the last digit's right half and the rail's end stand past it
    kSportThick = 11,
    kSportRailGap = 3,
    kSportRailThick = 2,
    kSportTick = 5,
    kSportDigitY = kSportYt + kSportThick + 5,
    kSportGearY = 41, kSportGearPercent = 57, kSportLetterPercent = 40,
    kSportLineY = 92, kSportModeY = 99,
    kSportMidX = 92            // the gear's and the mode's middle: below the level part, and COMFORT+ still fits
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

// BMW CDS driving.mode integer mapping: 2 Comfort, 3 Basic, 4 Sport, 5 Sport+, 6 Race, 7 EcoPro, 8 EcoPro+, 9 Comfort+.
// 3 is the mode an F15 30d starts in (nbt-aacp's logs of 2026-12-28 and 30; 0 with the ignition off), which that car calls
// COMFORT; it has no mode named Basic. The others were not seen in the car yet
// Returns 0 when not known (no static fallback label).
inline const char* driveModeLabel(int mode) {
    switch (mode) {
        case 2: return "COMFORT";
        case 3: return "COMFORT";
        case 4: return "SPORT";
        case 5: return "SPORT+";
        case 6: return "RACE";
        case 7: return "ECO PRO";
        case 8: return "ECO PRO+";
        case 9: return "COMFORT+";
        default: return 0;
    }
}

inline void sportPt(Shape& s, int x, int y) {
    const Point p = {x, y};
    if (s.empty() || s.back().x != p.x || s.back().y != p.y) s.push_back(p);
}

inline void pushColoured(std::vector<ColouredShape>& out, uint8_t colour, const Shape& shape) {
    if (shape.size() < 3) return;
    ColouredShape cs;
    cs.colour = colour;
    cs.shape = shape;
    out.push_back(cs);
}

// smooth upper edge of the hockey stick for r in [0, maxK]: straight diagonal [0..0.7], quadratic Bezier bend [0.7..1.3],
// then level horizontal [1.3..maxK]
inline void sportEdge(double r, int maxK, double& x, double& y) {
    const double step = double(kSportX1 - kSportScaleX1) / double(maxK > 1 ? maxK - 1 : 5);
    const double b0x = kSportX0 + (kSportXb - kSportX0) * 0.72;
    const double b0y = kSportY0 + (kSportYt - kSportY0) * 0.72;
    const double b2x = kSportScaleX1 + 0.3 * step;
    if (r <= 0.7) {
        const double u = r / 0.7;
        x = kSportX0 + (b0x - kSportX0) * u;
        y = kSportY0 + (b0y - kSportY0) * u;
    } else if (r < 1.3) {
        // control point on the horizontal line along the diagonal tangent
        const double b1x = b0x + (b0y - kSportYt);
        const double t = (r - 0.7) / 0.6, u = 1.0 - t;
        x = u * u * b0x + 2.0 * u * t * b1x + t * t * b2x;
        y = u * u * b0y + 2.0 * u * t * kSportYt + t * t * kSportYt;
    } else {
        x = kSportScaleX1 + (r - 1.0) * step;
        y = kSportYt;
    }
}

// point offset perpendicular (down / right) from sportEdge(r) by `off` pixels
inline void sportOffset(double r, int maxK, double off, int& ox, int& oy) {
    const double eps = 0.02;
    const double ra = r - eps < 0.0 ? 0.0 : r - eps;
    const double rb = r + eps > double(maxK) ? double(maxK) : r + eps;
    double ax, ay, bx, by, px, py;
    sportEdge(ra, maxK, ax, ay);
    sportEdge(rb, maxK, bx, by);
    sportEdge(r, maxK, px, py);
    const double dx = bx - ax, dy = by - ay;
    const double len = sqrt(dx * dx + dy * dy);
    const double nx = len > 1e-6 ? -dy / len : 0.0;
    const double ny = len > 1e-6 ? dx / len : 1.0;
    ox = int(floor(px + nx * off + 0.5));
    oy = int(floor(py + ny * off + 0.5));
}

// emits a single smooth curved outline polygon along the hockey stick from r0 to r1 between perpendicular offsets
// nearOff and farOff (4..10 vertices, always <= kShapePoints)
inline Shape sportRibbon(double r0, double r1, double nearOff, double farOff, int maxK) {
    Shape s;
    if (r1 - r0 < 0.01) return s;
    const double cuts[] = {0.0, 0.7, 1.0, 1.3, double(maxK)};
    double pts[6];
    int n = 0;
    pts[n++] = r0;
    for (int i = 0; i < 5; ++i)
        if (cuts[i] > r0 + 0.01 && cuts[i] < r1 - 0.01) pts[n++] = cuts[i];
    pts[n++] = r1;
    for (int i = 0; i < n; ++i) {
        int x, y;
        sportOffset(pts[i], maxK, nearOff, x, y);
        sportPt(s, x, y);
    }
    for (int i = n - 1; i >= 0; --i) {
        int x, y;
        sportOffset(pts[i], maxK, farOff, x, y);
        sportPt(s, x, y);
    }
    return s;
}

// top border rail (curved diagonal+bend piece + horizontal comb with all ticks 1..maxK): 2 polygons total, <= 24 pts each
inline void sportRail(std::vector<ColouredShape>& out, int maxK) {
    const double nearOff = -(kSportRailGap + kSportRailThick);
    const double farOff = -kSportRailGap;
    pushColoured(out, kSportInkColour, sportRibbon(0.0, 1.3, nearOff, farOff, maxK));
    const int ryTop = kSportYt - kSportRailGap - kSportRailThick;
    const int ryBot = kSportYt - kSportRailGap;
    const int x1 = kSportScaleX1;
    const int xMax = kSportX1;
    Shape comb;
    sportPt(comb, x1 - 2, ryTop);
    sportPt(comb, xMax + 2, ryTop);
    for (int k = maxK; k >= 1; --k) {
        const double u = double(k - 1) / double(maxK - 1);
        const int x = int(floor(kSportScaleX1 + (kSportX1 - kSportScaleX1) * u + 0.5));
        if (k < maxK) sportPt(comb, x + 2, ryBot);
        sportPt(comb, x, ryBot + kSportTick);
        if (k > 1) sportPt(comb, x - 2, ryBot);
    }
    pushColoured(out, kSportInkColour, comb);
}

// compact non-slit glyphs in a 10 x 12 box: closed loops are 2-3 overlapping simple polygons (like gear.hpp).
// -1 ends a polygon, -2 ends the character.
inline const signed char* sportGlyphStrokes(char c) {
    static const signed char g0[] = {10,0, 0,0, 0,12, 10,12, 10,10, 2,10, 2,2, 10,2, -1, 8,0, 10,0, 10,12, 8,12, -1, -2};
    static const signed char g1[] = {4,0, 7,0, 7,12, 4,12, 4,3, 1,4, 1,2, -1, -2};
    static const signed char g2[] = {0,0, 10,0, 10,7, 2,7, 2,10, 10,10, 10,12, 0,12, 0,5, 8,5, 8,2, 0,2, -1, -2};
    static const signed char g3[] = {0,0, 10,0, 10,12, 0,12, 0,10, 8,10, 8,7, 2,7, 2,5, 8,5, 8,2, 0,2, -1, -2};
    static const signed char g4[] = {0,0, 2,0, 2,5, 8,5, 8,0, 10,0, 10,12, 8,12, 8,7, 0,7, -1, -2};
    static const signed char g5[] = {10,0, 0,0, 0,7, 8,7, 8,10, 0,10, 0,12, 10,12, 10,5, 2,5, 2,2, 10,2, -1, -2};
    static const signed char g6[] = {10,0, 0,0, 0,12, 10,12, 10,10, 2,10, 2,2, 10,2, -1, 0,5, 10,5, 10,12, 8,12, 8,7, 0,7, -1, -2};
    static const signed char g7[] = {0,0, 10,0, 10,2, 5,12, 2,12, 7,2, 0,2, -1, -2};
    static const signed char g8[] = {10,0, 0,0, 0,12, 10,12, 10,10, 2,10, 2,2, 10,2, -1, 8,0, 10,0, 10,12, 8,12, 8,7, 0,7, 0,5, 8,5, -1, -2};
    static const signed char gA[] = {0,12, 0,0, 10,0, 10,12, 8,12, 8,2, 2,2, 2,12, -1, 1,5, 9,5, 9,7, 1,7, -1, -2};
    static const signed char gB[] = {9,0, 0,0, 0,12, 9,12, 9,10, 2,10, 2,2, 9,2, -1, 8,0, 10,2, 10,5, 8,6, 10,7, 10,10, 8,12, 8,7, 1,7, 1,5, 8,5, -1, -2};
    static const signed char gC[] = {10,0, 0,0, 0,12, 10,12, 10,10, 2,10, 2,2, 10,2, -1, -2};
    static const signed char gE[] = {10,0, 0,0, 0,12, 10,12, 10,10, 2,10, 2,7, 8,7, 8,5, 2,5, 2,2, 10,2, -1, -2};
    static const signed char gF[] = {10,0, 0,0, 0,12, 2,12, 2,7, 8,7, 8,5, 2,5, 2,2, 10,2, -1, -2};
    static const signed char gI[] = {2,0, 8,0, 8,2, 6,2, 6,10, 8,10, 8,12, 2,12, 2,10, 4,10, 4,2, 2,2, -1, -2};
    static const signed char gM[] = {0,12, 0,0, 2,0, 5,5, 8,0, 10,0, 10,12, 8,12, 8,4, 5,9, 2,4, 2,12, -1, -2};
    static const signed char gS[] = {10,0, 0,0, 0,7, 8,7, 8,10, 0,10, 0,12, 10,12, 10,5, 2,5, 2,2, 10,2, -1, -2};
    static const signed char gP[] = {0,0, 2,0, 2,12, 0,12, -1, 0,0, 10,0, 10,7, 0,7, 0,5, 8,5, 8,2, 0,2, -1, -2};
    static const signed char gR[] = {0,0, 2,0, 2,12, 0,12, -1, 0,0, 10,0, 10,7, 0,7, 0,5, 8,5, 8,2, 0,2, -1, 4,6, 7,6, 10,12, 7,12, -1, -2};
    static const signed char gT[] = {0,0, 10,0, 10,2, 6,2, 6,12, 4,12, 4,2, 0,2, -1, -2};
    static const signed char gPlus[] = {4,2, 6,2, 6,5, 9,5, 9,7, 6,7, 6,10, 4,10, 4,7, 1,7, 1,5, 4,5, -1, -2};
    switch (c) {
        case '0': case 'O': return g0;
        case '1': return g1; case '2': return g2; case '3': return g3; case '4': return g4;
        case '5': return g5; case '6': return g6; case '7': return g7; case '8': return g8;
        case 'A': return gA; case 'B': return gB; case 'C': return gC; case 'E': return gE;
        case 'F': return gF; case 'I': return gI; case 'M': return gM; case 'S': return gS;
        case 'P': return gP; case 'R': return gR; case 'T': return gT; case '+': return gPlus;
        default: return 0;
    }
}

inline void pushSportGlyph(std::vector<ColouredShape>& out, uint8_t colour, char c, int x, int y, int w = 10, int h = 12) {
    const signed char* p = sportGlyphStrokes(c);
    while (p && *p != -2) {
        Shape s;
        for (; *p >= 0; p += 2) sportPt(s, x + (p[0] * w + 5) / 10, y + (p[1] * h + 6) / 12);
        ++p;
        pushColoured(out, colour, s);
    }
}

// the whole Sport HUD drawing, ordered by colour so style changes are minimal (3 calls)
// oneColour: on a cluster whose colours are not known but for 04 the unlit band is a thin line along its lower edge, as the dial's
inline std::vector<ColouredShape> sportShapes(int lit, int maxRpm, char gear, int driveMode = 0, bool oneColour = false, char letter = 0) {
    const int maxK = maxRpm >= 7500 ? 8 : maxRpm >= 6500 ? 7 : 6;
    std::vector<ColouredShape> out;
    // 1. unlit background track (1 smooth curved outline)
    pushColoured(out, oneColour ? kSportInkColour : kSportTrackColour,
                 sportRibbon(0.0, double(maxK), oneColour ? double(kSportThick - 3) : 0.0, double(kSportThick), maxK));
    // 2. active rpm fill (1 smooth curved outline)
    if (lit > 0) {
        const double r = double(lit) * double(maxK) / double(kSportSteps);
        pushColoured(out, oneColour ? kSportInkColour : kSportFillColour, sportRibbon(0.0, r, 0.0, double(kSportThick), maxK));
    }
    // 3. top border rail + ticks
    sportRail(out, maxK);
    // 4. scale digits 0..maxK evenly aligned under the rail ticks
    const int dw = maxK >= 8 ? 8 : 9, dh = 10;
    pushSportGlyph(out, kSportInkColour, '0', kSportX0 + 7, kSportY0 + 11, dw, dh);
    for (int k = 1; k <= maxK; ++k) {
        const double u = double(k - 1) / double(maxK - 1);
        const int x = int(floor(kSportScaleX1 + (kSportX1 - kSportScaleX1) * u + 0.5)) - dw / 2;
        pushSportGlyph(out, kSportInkColour, char('0' + k), x, kSportDigitY, dw, dh);
    }
    // 5. large gear centred below the horizontal part of the band
    const int midX = kSportMidX;
    const int gw = 40 * kSportGearPercent / 100;
    const std::vector<Shape> gs = gearShapes(gear, midX - gw / 2, kSportGearY, kSportGearPercent);
    for (size_t i = 0; i < gs.size(); ++i) pushColoured(out, kSportInkColour, gs[i]);
    // ... and D, S or M before it, on the same line
    const int tall = 80 * kSportLetterPercent / 100, wide = 40 * kSportLetterPercent / 100;
    const std::vector<Shape> ls = gearShapes(letter, midX - gw / 2 - 8 - wide, kSportGearY + 80 * kSportGearPercent / 100 - tall, kSportLetterPercent);
    for (size_t i = 0; i < ls.size(); ++i) pushColoured(out, kSportInkColour, ls[i]);
    // 6. horizontal divider and live driving mode label (only when driving.mode is known; no static text)
    const char* const label = driveModeLabel(driveMode);
    if (label && label[0]) {
        Shape div;
        sportPt(div, midX - 50, kSportLineY); sportPt(div, midX + 50, kSportLineY);
        sportPt(div, midX + 50, kSportLineY + 2); sportPt(div, midX - 50, kSportLineY + 2);
        pushColoured(out, kSportInkColour, div);
        int len = 0;
        while (label[len]) ++len;
        const int lw = 10, lh = 12, gap = 3, total = len * lw + (len - 1) * gap;
        for (int i = 0; i < len; ++i)
            pushSportGlyph(out, kSportInkColour, label[i], midX - total / 2 + i * (lw + gap), kSportModeY, lw, lh);
    }
    return out;
}

}
#endif
