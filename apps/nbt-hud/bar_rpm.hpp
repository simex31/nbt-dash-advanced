// SPDX-License-Identifier: GPL-3.0-only
// The rpm of a full bar in the HUD, chosen in OPTION > HUD settings > Bar max rpm: the page writes the number into
// its file, the service reads it. Shared by both, so neither offers or takes a number the other does not know.
#ifndef APPS_NBT_HUD_BAR_RPM_HPP
#define APPS_NBT_HUD_BAR_RPM_HPP
#include <stdlib.h>
namespace hud {
enum { kBarRpmFirst = 6000, kBarRpmStep = 1000, kBarRpmCount = 3, kBarRpmDefault = 6000 };

inline int barRpmAt(unsigned i) { return kBarRpmFirst + int(i) * kBarRpmStep; }

// the file's line as one of the choices, or otherwise (also for the 4000 and 5000 of older versions)
inline int barRpm(const char* text, int otherwise) {
    char* end = 0;
    const long v = strtol(text, &end, 10);
    if (end == text || (*end && *end != '\n' && *end != '\r')) return otherwise;
    for (unsigned i = 0; i < unsigned(kBarRpmCount); ++i) if (v == barRpmAt(i)) return int(v);
    return otherwise;
}
}
#endif
