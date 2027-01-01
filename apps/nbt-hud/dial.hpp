// SPDX-License-Identifier: GPL-3.0-only
// The rpm dial in the HUD (design C): a ring of 270 degrees, open at the bottom, that fills up in 12 segments, with the
// gear in the middle. It stands in the arrow's drawing area of 207 x 152 (gear.hpp), right of the arrow's own place:
// BMW's bar and texts cover the area's left side, to x 17 beside the bar and to about x 45 beside a rpm of four digits
// (photo of an F15, 2026-12-28: a ring from x 14 on had its left side cut off).
//
// Two shapes, not twelve: each command to the cluster takes 15 ms (main.cpp), and a drawing goes into two areas. Each
// half of the ring is one filled comb: a thin band along the outside, which stays, and a tooth inwards for each lit
// segment. Halves, because this cluster filled a hollow ring drawn whole, while half rings came out as drawn
// (nbt_cluster, kFullRingX and vectorSign).
#ifndef APPS_NBT_HUD_DIAL_HPP
#define APPS_NBT_HUD_DIAL_HPP

#include <math.h>
#include "apps/nbt-hud/gear.hpp"

namespace hud {

enum { kDialSegments = 12, kDialX = 98, kDialY = 60, kDialR = 50, kDialTrack = 3, kDialTooth = 12,
       kDialGearPercent = 62,
       kShapePoints = 98 };   // a polygon's command carries 400 bytes at most (nbt-aacp, CLUSTER-HUDTERMINAL.md)

// the lit segments: the nearest number, and once lit or dark a segment stays so until the rpm is a tenth of a segment
// past the change, so a steady engine does not make one blink. was: those lit now, -1 none drawn yet
inline int dialLit(int rpm, int maxRpm, int was) {
    if (rpm < 0) rpm = 0;
    if (rpm > maxRpm) rpm = maxRpm;
    const int lit = (rpm * kDialSegments * 2 + maxRpm) / (2 * maxRpm);
    const int at = rpm * kDialSegments * 10;                                       // in tenths of a segment, times maxRpm
    if (lit == was + 1 && was >= 0 && at < (was * 10 + 6) * maxRpm) return was;
    if (lit == was - 1 && at > (was * 10 - 6) * maxRpm) return was;
    return lit;
}

inline void dialPoint(Shape& s, double degrees, int r) {
    const double a = degrees * 3.14159265358979 / 180;
    const Point p = {int(floor(kDialX + r * cos(a) + 0.5)), int(floor(kDialY + r * sin(a) + 0.5))};
    if (s.empty() || s.back().x != p.x || s.back().y != p.y) s.push_back(p);
}

// half 0: the left one, from the lower left to the top; half 1: on to the lower right. Degrees go clockwise from the right
inline Shape dialHalf(int half, int lit) {
    enum { kHalf = kDialSegments / 2 };
    const double step = 270.0 / kDialSegments, gap = 1.8, from = 135 + half * 135.0;
    const double end = from + 135 + (half ? 0 : 4);        // the halves overlap at the top: no slit
    const int track = kDialR - kDialTrack, tooth = kDialR - kDialTooth;
    Shape s;
    for (int i = 0; i < 2 * kHalf; ++i) dialPoint(s, from + i * step / 2, kDialR);
    dialPoint(s, end, kDialR);
    dialPoint(s, end, track);
    for (int k = kHalf - 1; k >= 0; --k) {
        const double a = from + k * step, b = a + step;
        if (half * kHalf + k >= lit) { dialPoint(s, b, track); dialPoint(s, a + step / 2, track); continue; }
        dialPoint(s, b - gap, track); dialPoint(s, b - gap, tooth); dialPoint(s, a + step / 2, tooth);
        dialPoint(s, a + gap, tooth); dialPoint(s, a + gap, track);
    }
    dialPoint(s, from, track);
    return s;
}

// the whole drawing; gear 0: the ring alone. letter: D, S or M below the gear, in the ring's opening
inline std::vector<Shape> dialShapes(int lit, char gear, char letter = 0) {
    const int w = 40 * kDialGearPercent / 100, h = 80 * kDialGearPercent / 100;
    std::vector<Shape> all = gearShapes(gear, kDialX - w / 2, kDialY - h / 2, kDialGearPercent);
    enum { kLetterPercent = 28, kLetterY = 89 };
    const std::vector<Shape> l = gearShapes(letter, kDialX - 20 * kLetterPercent / 100, kLetterY, kLetterPercent);
    all.insert(all.end(), l.begin(), l.end());
    all.insert(all.begin(), dialHalf(1, lit));
    all.insert(all.begin(), dialHalf(0, lit));
    return all;
}

}
#endif
