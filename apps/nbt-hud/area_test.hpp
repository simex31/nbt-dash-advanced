// SPDX-License-Identifier: GPL-3.0-only
// HUD settings > Area test: where the colour HUD's other drawing areas stand in the windscreen, and how far left the
// arrow's own one can be drawn into. The first gets a picture (picture.hpp), as it shows no shapes; the others a frame
// along their edges and their number at the left, in the middle and at the right, so a photo shows the place and what is
// cut off. For a parked car; the ticks are RAM files the page removes at every start of iDrive.
// What an F15 showed on 2026-12-30: docs/CAR-LOGS-F15-30D.md.
#ifndef APPS_NBT_HUD_AREA_TEST_HPP
#define APPS_NBT_HUD_AREA_TEST_HPP

#include "apps/nbt-hud/gear.hpp"

namespace hud {

// pairs of areas, as nbt_cluster knows them (kF15Hud): 15/16 BMW's pictures of junctions, 286 x 150 on three cars; 0A/0B
// the lane row; 08/09 the guiding arrow's, with a black background. The last two's sizes are a guess: the F15 answers
// 0 x 0 for them
struct TestArea { unsigned a, b; int w, h; };
enum { kTestAreas = 3 };
inline const TestArea& testArea(int i) {
    static const TestArea areas[kTestAreas] = {{0x15, 0x16, 286, 150}, {0x0A, 0x0B, 207, 152}, {0x08, 0x09, 207, 152}};
    return areas[i];
}
inline bool testTakesPicture(int i) { return testArea(i).a == 0x15; }
inline int testOf(unsigned area) {
    for (int i = 0; i < kTestAreas; ++i) if (area == testArea(i).a || area == testArea(i).b) return i;
    return -1;
}

// the fourth test: how far left of its 0 the arrow's own area (04/05) can be drawn into, x as a signed number. 4 stands
// inside, 5, 6 and 7 each kLeftStep further left: the digits seen say where it ends. 0 is about where "rpm" ends in the
// HUD (photos of the F15, 2026-12-28)
enum { kLeftTest = kTestAreas, kLeftDigits = 4, kLeftFirst = 10, kLeftStep = 70 };
inline std::vector<Shape> leftShapes() {
    std::vector<Shape> all;
    for (int i = 0; i < kLeftDigits; ++i) {
        const std::vector<Shape> digit = gearShapes(char('4' + i), kLeftFirst - i * kLeftStep);
        all.insert(all.end(), digit.begin(), digit.end());
    }
    return all;
}

inline Shape testBox(int x0, int y0, int x1, int y1) {
    const Point p[] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    return Shape(p, p + 4);
}
inline std::vector<Shape> testShapes(int i, int w, int h) {
    enum { kLine = 3, kGap = 8 };
    std::vector<Shape> all;
    const int r = w - 1, b = h - 1;
    all.push_back(testBox(0, 0, r, kLine));
    all.push_back(testBox(0, b - kLine, r, b));
    all.push_back(testBox(0, 0, kLine, b));
    all.push_back(testBox(r - kLine, 0, r, b));
    const int high = (h - 2 * kGap) * 100 / 80, wide = (w - 2 * kGap) * 100 / 40, fits = high < wide ? high : wide;
    const int percent = fits > 100 ? 100 : fits;                   // of a number 40 x 80
    const int digit = 40 * percent / 100, y = (h - 80 * percent / 100) / 2;
    const int at[] = {kGap, (w - digit) / 2, w - kGap - digit};
    for (int k = 0; k < 3 && percent > 10; ++k) {
        if (k != 1 && w < 3 * digit + 4 * kGap) continue;         // narrow: only the one in the middle
        const std::vector<Shape> number = gearShapes(char('1' + i), at[k], y, percent);
        all.insert(all.end(), number.begin(), number.end());
    }
    return all;
}

}
#endif
