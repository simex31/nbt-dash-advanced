// SPDX-License-Identifier: GPL-3.0-only
// A picture for the cluster (ImageAddBitmap, 0xC05) and the test patterns for HUD settings > Area test.
//
// The areas 15 and 16 confirm shapes and show none of them (F15, 2026-12-30); a picture is seen there on an F10
// (nbt-aacp, PR 462) and on an F15 with an NBT Evo (LeongKY's HUD-Plus guide). What is known of the format:
//   [area u16][x i16][y i16][file type][part 1][of 1][picture's number][data]
//   - "part 1 of 0", as nbt_cluster sends it to a 6WB, shows nothing on a 6WA (PR 462)
// format 0x01 (6WA-full): headerless, picture has to be exactly as large as its area
// data, NBT_RLE32: [0x80 | n][A B G R] is n times that pixel, n 2 to 127; [n][n x A B G R] single ones; rows without
//   a break, zeros at the end up to a multiple of 8 bytes, at least one. A = 0 is transparent
// on transmission type 0 more than about 6 KB fail with error 0C; PR 462 sends 0x15 pictures on tx 3 (junction channel)
#ifndef APPS_NBT_HUD_PICTURE_HPP
#define APPS_NBT_HUD_PICTURE_HPP

#include <stddef.h>
#include <stdint.h>
#include <vector>

namespace hud {

enum { kPictureMax = 5800 };          // bytes of data: below the 6 KB with its ten bytes in front

struct Picture {
    int w, h;
    std::vector<uint32_t> px;         // 0xAARRGGBB
    Picture(int width, int height) : w(width), h(height), px(size_t(width) * size_t(height), 0) {}
    void box(int x0, int y0, int x1, int y1, uint32_t colour) {      // x1 and y1 are the first ones outside
        for (int y = y0 < 0 ? 0 : y0; y < y1 && y < h; ++y)
            for (int x = x0 < 0 ? 0 : x0; x < x1 && x < w; ++x) px[size_t(y) * size_t(w) + size_t(x)] = colour;
    }
};

inline void putPixel(std::vector<uint8_t>& out, uint32_t c) {
    out.push_back(uint8_t(c >> 24)); out.push_back(uint8_t(c)); out.push_back(uint8_t(c >> 8)); out.push_back(uint8_t(c >> 16));
}
inline std::vector<uint8_t> packPicture(const Picture& p) {
    std::vector<uint8_t> out;
    std::vector<uint32_t> single;
    const size_t all = p.px.size();
    for (size_t i = 0; i <= all;) {
        size_t n = i < all ? 1 : 0;
        while (n && n < 127 && i + n < all && p.px[i + n] == p.px[i]) ++n;
        if (n == 1) single.push_back(p.px[i]);
        if (!single.empty() && (n != 1 || single.size() == 127)) {
            out.push_back(uint8_t(single.size()));
            for (size_t k = 0; k < single.size(); ++k) putPixel(out, single[k]);
            single.clear();
        }
        if (!n) break;
        if (n > 1) { out.push_back(uint8_t(0x80 | n)); putPixel(out, p.px[i]); }
        i += n;
    }
    out.insert(out.end(), 8 - out.size() % 8, 0);
    return out;
}

// simple blocky digits 1 or 2 inside [x, x + span) x [y, y + tall) so photos show which test ran
inline void drawTestDigit(Picture& p, int digit, int x, int y, int span, int tall, int stroke, uint32_t colour) {
    if (digit == 2) {
        const int mid = y + (tall - stroke) / 2;
        p.box(x, y, x + span, y + stroke, colour);
        p.box(x + span - stroke, y, x + span, mid + stroke, colour);
        p.box(x, mid, x + span, mid + stroke, colour);
        p.box(x, mid, x + stroke, y + tall, colour);
        p.box(x, y + tall - stroke, x + span, y + tall, colour);
    } else {
        const int cx = x + (span - stroke) / 2;
        p.box(cx, y, cx + stroke, y + tall, colour);
        p.box(cx - stroke / 2, y + stroke / 2, cx, y + stroke, colour);
    }
}

// what area test 1 and 2 show: yellow corners, three white digits (1 or 2) at left, middle and right, and below
// them blocks of colour that begin at the very left, so a photo shows the place, what is cut off, and which colours
// stay with the headlights on
enum { kTestColours = 5 };
inline uint32_t testColour(int i) {
    static const uint32_t colours[kTestColours] = {0xFFFF0000u, 0xFFFFFFFFu, 0xFFFFC000u, 0xFF00C000u, 0xFF0060FFu};
    return colours[i];
}
inline Picture testPicture(int w, int h, int digit = 1) {
    Picture p(w, h);
    const int line = 3, corner = h / 10 > line ? h / 10 : line;
    const uint32_t white = 0xFFFFFFFFu, yellow = 0xFFFFC000u;
    for (int k = 0; k < 4; ++k) {
        const bool right = (k & 1) != 0, low = (k & 2) != 0;
        p.box(right ? w - corner : 0, low ? h - line : 0, right ? w : corner, low ? h : line, yellow);
        p.box(right ? w - line : 0, low ? h - corner : 0, right ? w : line, low ? h : corner, yellow);
    }
    const int tall = h / 3, stroke = w / 40 + 1, span = w / 10 + 1, top = h / 6, gap = w / 14;
    const int at[] = {gap, (w - span) / 2, w - gap - span};
    for (int k = 0; k < 3; ++k) drawTestDigit(p, digit, at[k], top, span, tall, stroke, white);
    const int block = w / 7, from = h * 6 / 10, to = h * 8 / 10;
    for (int k = 0; k < kTestColours; ++k) p.box(k * block, from, (k + 1) * block, to, testColour(k));
    return p;
}

}
#endif
