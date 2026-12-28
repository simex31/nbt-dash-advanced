// SPDX-License-Identifier: GPL-3.0-only
// When the reader may talk on the tunnel at all. Car lessons (docs/FINDINGS.md):
//   - polling with the page hidden kept the car's MOST ring and head unit awake after locking (nbt-android-auto #51,
//     F10 2015 and F34 2014): only a fresh request from the visible page lets the reader send
//   - nbt-aacp writes /fs/ram3/nbt-aa-hmi-down (BimmerConnect Lite: /fs/ram3/bcl-hmi-down) while iDrive is down;
//     nothing is sent then either
//   - the reader leaves 10 s after the page stops asking, so no process lingers
#ifndef NBT_DASH_CORE_DEMAND_HPP
#define NBT_DASH_CORE_DEMAND_HPP

#include "core/records.hpp"

namespace dash {

enum { kIdleExitMs = 10000 };

#define NBT_DASH_HMI_DOWN "/fs/ram3/nbt-aa-hmi-down"
#define NBT_DASH_HMI_DOWN_LITE "/fs/ram3/bcl-hmi-down"   // BimmerConnect Lite's name for the same marker

struct Policy {
    enum Verdict { kSend, kPause, kExit, kBad };

    long long last_wanted_ms;
    explicit Policy(long long start_ms) : last_wanted_ms(start_ms) {}

    // want_text: the want file's content, or null when there is none; now_ms: monotonic clock
    Verdict check(const char* want_text, long long now_ms, bool hmi_down, Want& want) {
        want = Want();
        bool fresh = false;
        if (want_text) {
            if (!parseWant(want_text, want)) return kBad;
            if (want.ms > now_ms + 1000) return kBad;            // from the future: clocks do not agree
            fresh = now_ms - want.ms < kWantMaxAgeMs;
        }
        if (fresh && !hmi_down) { last_wanted_ms = now_ms; return kSend; }
        return now_ms - last_wanted_ms >= kIdleExitMs ? kExit : kPause;
    }
};

}

#endif
