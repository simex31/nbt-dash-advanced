// SPDX-License-Identifier: GPL-3.0-only
// HUD settings > Area test: parked-car probes of the colour HUD's wide bitmap surface (15/16) and remaining
// HUDTerminal handles.
//   1: 286 x 150 coloured picture in 15 and 16 on Frame 1 (tx = 0, texts stay beside it)
//   2: 286 x 150 coloured picture in 15 on Frame 3 (PR 462 overlay sequence: hide 01/02/03/0F/12/14/15/16, C05 on
//      tx = 3, wait 1 s, swap 16->15 and 01->03, re-show 01; undone on untick)
//   3: read-only ImageGetSize (0xC04) scan of handles 0x01..0x3F on 82/00 plus 0x15 on 82/02
// For a parked car; the ticks are RAM files the page removes at every start of iDrive.
#ifndef APPS_NBT_HUD_AREA_TEST_HPP
#define APPS_NBT_HUD_AREA_TEST_HPP

namespace hud {

enum {
    kTestFrame1 = 0,
    kTestFrame3 = 1,
    kTestScan = 2,
    kTestCount = 3
};

// colour HUD wide surface and frames (F15/F10 6WA-full, PR 462, HUD-Plus guide & clusterhud-service #4)
enum {
    kFrame1 = 0x01,
    kFrame2 = 0x02,
    kFrame3 = 0x03,
    kJunctionUnit = 0x0F,
    kJunctionDist = 0x12,
    kJunctionBar = 0x14,
    kWideA = 0x15,
    kWideB = 0x16,
    kWideW = 286,
    kWideH = 150,
    kFormatRaw = 0x01
};

// test 3: read-only C04 sweep
enum {
    kScanFirst = 0x01,
    kScanLast = 0x3F,
    kScanBatch = 4,
    kScanHudInst = 2
};

inline bool testUsesWide(int i) { return i == kTestFrame1 || i == kTestFrame3; }

inline const char* testName(int i) {
    static const char* const names[kTestCount] = {
        "wide area on frame 1 (15, 16)",
        "wide area on frame 3 (15, 16)",
        "handle scan (01..3F + 82/02)"
    };
    return i >= 0 && i < kTestCount ? names[i] : "?";
}

}
#endif
