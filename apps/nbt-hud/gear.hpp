// SPDX-License-Identifier: GPL-3.0-only
// The gear in the HUD: what iDrive's driving.gear numbers mean, and the shapes of the large drawn gear (design B).
//
// The numbers (CDS driving.gear): 1 N, 2 R, 3 P (nbt-aacp's pdc_state.hpp, car 2026-12-13); on the F15 30d's 8-speed
// 5 to 10 are the gears 1 to 6: pulling away begins at 5 and it moves by one at a time (drives of 2026-12-27 and 28). 11
// and 12 for the gears 7 and 8 follow from that and were not seen yet. 15 is a manual gearbox's "not available". Nothing found
// tells D from S or M: iDrive hands this number on as the car sends it, one byte (05/00 228), and has no value for the lever.
// The gearbox itself can be asked (lever.hpp).
#ifndef APPS_NBT_HUD_GEAR_HPP
#define APPS_NBT_HUD_GEAR_HPP

#include <stddef.h>
#include <vector>

namespace hud {

// 'P', 'R', 'N', '1' to '8', or 0 when not known
inline char gearLetter(int number) {
    return number == 1 ? 'N' : number == 2 ? 'R' : number == 3 ? 'P' : number >= 5 && number <= 12 ? char('1' + number - 5) : 0;
}

struct Point { int x, y; };
typedef std::vector<Point> Shape;

// The letter as filled shapes in a box 40 wide and 80 high: this HUD layout shows filled polygons only (nbt_cluster), so
// a letter with a hole is made of two or three that overlap. -1 ends a shape, -2 the letter.
inline const signed char* gearStrokes(char c) {
    static const signed char g1[] = {14,0, 26,0, 26,80, 14,80, 14,16, 4,22, 4,10, -1, -2};
    static const signed char g2[] = {0,0, 40,0, 40,46, 12,46, 12,68, 40,68, 40,80, 0,80, 0,34, 28,34, 28,12, 0,12, -1, -2};
    static const signed char g3[] = {0,0, 40,0, 40,80, 0,80, 0,68, 28,68, 28,46, 8,46, 8,34, 28,34, 28,12, 0,12, -1, -2};
    static const signed char g4[] = {0,0, 12,0, 12,34, 28,34, 28,0, 40,0, 40,80, 28,80, 28,46, 0,46, -1, -2};
    static const signed char g5[] = {40,0, 0,0, 0,46, 28,46, 28,68, 0,68, 0,80, 40,80, 40,34, 12,34, 12,12, 40,12, -1, -2};
    static const signed char g6[] = {40,0, 0,0, 0,80, 40,80, 40,68, 12,68, 12,12, 40,12, -1,
                                     6,34, 40,34, 40,80, 28,80, 28,46, 6,46, -1, -2};
    static const signed char g7[] = {0,0, 40,0, 40,12, 20,80, 7,80, 27,12, 0,12, -1, -2};
    static const signed char g8[] = {40,0, 0,0, 0,80, 40,80, 40,68, 12,68, 12,12, 40,12, -1,
                                     6,34, 28,34, 28,6, 40,0, 40,80, 28,74, 28,46, 6,46, -1, -2};
    static const signed char gP[] = {0,0, 40,0, 40,46, 6,46, 6,34, 28,34, 28,12, 0,12, -1, 0,0, 12,0, 12,80, 0,80, -1, -2};
    static const signed char gR[] = {0,0, 40,0, 40,46, 6,46, 6,34, 28,34, 28,12, 0,12, -1, 0,0, 12,0, 12,80, 0,80, -1,
                                     13,40, 26,40, 40,80, 27,80, -1, -2};
    static const signed char gN[] = {0,0, 12,0, 28,50, 28,0, 40,0, 40,80, 28,80, 12,30, 12,80, 0,80, -1, -2};
    // D, S and M of the gearbox's lever (lever.hpp). The S bends where the 5 has corners: "S5" must not read as "55"
    static const signed char gD[] = {0,0, 12,0, 12,80, 0,80, -1, 6,0, 26,0, 40,14, 40,66, 26,80, 6,80, 6,68, 22,68, 28,62, 28,18, 22,12, 6,12, -1, -2};
    static const signed char gS[] = {12,0, 38,0, 38,12, 15,12, 12,15, 12,29, 17,34, 29,34, 40,45, 40,68, 28,80, 2,80, 2,68, 25,68, 28,65,
                                     28,51, 23,46, 11,46, 0,35, 0,12, -1, -2};
    static const signed char gM[] = {0,0, 12,0, 20,24, 28,0, 40,0, 40,80, 28,80, 28,34, 22,52, 18,52, 12,34, 12,80, 0,80, -1, -2};
    static const signed char* const digits[] = {g1, g2, g3, g4, g5, g6, g7, g8};
    return c >= '1' && c <= '8' ? digits[c - '1'] : c == 'P' ? gP : c == 'R' ? gR : c == 'N' ? gN : c == 'D' ? gD : c == 'S' ? gS : c == 'M' ? gM : 0;
}

// where BMW's own arrow stands in the drawing area of 207 x 152 on this car: x 60 to 114, y 0 to 114 (nbt_cluster's log,
// 2026-12-27)
enum { kGearX = 67, kGearY = 17, kGearCut = 5 };

// percent: its size, 100 is 40 x 80 (the dial of dial.hpp has a smaller one)
inline std::vector<Shape> gearShapes(char c, int x = kGearX, int y = kGearY, int percent = 100) {
    std::vector<Shape> all;
    const signed char* p = gearStrokes(c);
    while (p && *p != -2) {
        Shape raw, s;
        for (; *p >= 0; p += 2) { const Point q = {p[0], p[1]}; raw.push_back(q); }
        ++p;
        for (size_t i = 0; i < raw.size(); ++i) {
            const Point a = raw[(i + raw.size() - 1) % raw.size()], q = raw[i], b = raw[(i + 1) % raw.size()];
            // the corners of the box are cut off, so the letter does not look like a block
            const bool corner = (q.x == 0 || q.x == 40) && (q.y == 0 || q.y == 80) &&
                                ((a.x == q.x && b.y == q.y) || (a.y == q.y && b.x == q.x));
            const Point at = {x + (q.x * percent + 50) / 100, y + (q.y * percent + 50) / 100};
            const int cut = (kGearCut * percent + 50) / 100;
            if (!corner) { s.push_back(at); continue; }
            const Point* const next[] = {&a, &b};
            for (int k = 0; k < 2; ++k) {
                Point c1 = at;
                c1.x += next[k]->x > q.x ? cut : next[k]->x < q.x ? -cut : 0;
                c1.y += next[k]->y > q.y ? cut : next[k]->y < q.y ? -cut : 0;
                s.push_back(c1);
            }
        }
        all.push_back(s);
    }
    return all;
}

// the large gear with the lever's letter before it, smaller and on the same line: "D4". 0: the gear alone, in its old place
inline std::vector<Shape> largeShapes(char gear, char letter) {
    enum { kPercent = 55, kLetterX = 46, kGearAfterX = 76 };
    if (!letter) return gearShapes(gear);
    std::vector<Shape> all = gearShapes(gear, kGearAfterX);
    const std::vector<Shape> l = gearShapes(letter, kLetterX, kGearY + 80 - 80 * kPercent / 100, kPercent);
    all.insert(all.end(), l.begin(), l.end());
    return all;
}

}
#endif
