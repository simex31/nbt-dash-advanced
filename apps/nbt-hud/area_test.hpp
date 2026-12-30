// SPDX-License-Identifier: GPL-3.0-only
// HUD settings > Area test: parked-car probes of the colour HUD's wide bitmap surface (15/16) and remaining
// HUDTerminal handles.
//   1: 286 x 150 coloured picture in 15 and 16 on Frame 1 (PR 462 method, texts stay beside it)
//   2: 286 x 150 coloured picture in 15 via Frame 3 swap (20E 0001 0003, HUD-Plus / Wraith method)
//   3: read-only ImageGetSize (0xC04) scan of handles 0x01..0x3F on 82/00 plus 0x15 on 82/02
//   4: negative-x (-80) and headered format 0x81 picture probes on 15 (tests whether 6WA honours x or format 81)
// For a parked car; the ticks are RAM files the page removes at every start of iDrive.
#ifndef APPS_NBT_HUD_AREA_TEST_HPP
#define APPS_NBT_HUD_AREA_TEST_HPP

namespace hud {

enum {
    kTestFrame1 = 0,
    kTestFrame3 = 1,
    kTestScan = 2,
    kTestProbe = 3,
    kTestCount = 4
};

// colour HUD wide surface and frames (F15/F10 6WA-full, HUD-Plus guide & clusterhud-service #4)
enum {
    kFrame1 = 0x01,
    kFrame3 = 0x03,
    kJunctionBar = 0x14,
    kWideA = 0x15,
    kWideB = 0x16,
    kWideW = 286,
    kWideH = 150
};

// test 3: read-only C04 sweep
enum {
    kScanFirst = 0x01,
    kScanLast = 0x3F,
    kScanBatch = 4,
    kScanHudInst = 2
};

// test 4: left-offset and headered-format probes on area 0x15
enum {
    kProbeX = -80,
    kProbeW = 32,
    kProbeH = 32,
    kFormatRaw = 0x01,
    kFormatHdr = 0x81
};

inline bool testUsesWide(int i) { return i == kTestFrame1 || i == kTestFrame3 || i == kTestProbe; }

inline const char* testName(int i) {
    static const char* const names[kTestCount] = {
        "wide area on frame 1 (15, 16)",
        "wide area on frame 3 (15, 16)",
        "handle scan (01..3F + 82/02)",
        "left picture probe (15: x=-80, fmt 81)"
    };
    return i >= 0 && i < kTestCount ? names[i] : "?";
}

}
#endif
