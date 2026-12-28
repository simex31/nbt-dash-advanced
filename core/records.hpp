// SPDX-License-Identifier: GPL-3.0-only
// The small text files the page and the reader swap in RAM (/fs/ram3 on the head unit), one writer each, replaced
// atomically. Same idea as the F10 dashboard's want and reply files.
//
//   want (page -> reader)    W1 <monotonic_ms> <value mask> <scan id>\n
//   values (reader -> page)  V1 <newest_ms> { <age_ms or -1> <tenths> } x value count\n
//   faults (reader -> page)  F1 <scan id> <scan_ms> <unit count>\n
//                            U <unit hex> <read|refused|silent|notread|unreachable> <nrc hex>
//                              <flags: 1 more than 64, 2 cut, 4 status bits not covered> <code count>\n
//                            D <code hex6> <status hex2> [<description>]\n   (code lines follow their unit; the
//                              description from dtc-texts.txt, core/dtctext.hpp, when the table has the code)
//   car (reader -> page)     I1 <unit hex> <known|noindex|silent|waiting> <index hex6> <SGBD or -> <profile file>\n
#ifndef NBT_DASH_CORE_RECORDS_HPP
#define NBT_DASH_CORE_RECORDS_HPP

#include "core/detect.hpp"
#include "core/dtctext.hpp"
#include <string>

namespace dash {

enum { kAgeLimitMs = 99999999, kWantMaxAgeMs = 500 };

struct Want {
    long long ms;
    unsigned mask, scan;
    Want() : ms(0), mask(0), scan(0) {}
};

inline bool parseWant(const char* text, Want& out) {
    out = Want();
    int used = 0;
    if (!text || sscanf(text, "W1 %lld %u %u%n", &out.ms, &out.mask, &out.scan, &used) != 3 || out.ms <= 0 ||
        text[used] != '\n' || text[used + 1]) { out = Want(); return false; }
    return true;
}

inline std::string formatValues(const Reader& r, unsigned count) {
    long long newest = 0;
    for (unsigned i = 0; i < count; ++i) if (r.value(i).time_ms > newest) newest = r.value(i).time_ms;
    char part[48];
    snprintf(part, sizeof part, "V1 %lld", newest);
    std::string out(part);
    for (unsigned i = 0; i < count; ++i) {
        const ValueState& v = r.value(i);
        long long age = v.time_ms ? newest - v.time_ms : -1;
        if (age > kAgeLimitMs) age = kAgeLimitMs;
        snprintf(part, sizeof part, " %lld %d", age, v.time_ms ? v.tenths : 0);
        out += part;
    }
    return out + "\n";
}

inline std::string formatFaults(const Reader& r, const Profile& p, const DtcTexts* texts = 0) {
    char line[64 + kDtcTextMax];
    snprintf(line, sizeof line, "F1 %u %lld %u\n", r.scanDone(), r.scanMs(), p.fault_count);
    std::string out(line);
    static const char* names[] = {"notread", "read", "refused", "silent", "unreachable"};
    for (unsigned u = 0; u < p.fault_count; ++u) {
        const FaultResult& f = r.faults(u);
        snprintf(line, sizeof line, "U %02X %s %02X %d %u\n", p.faults[u].unit, names[f.state], f.nrc,
                 (f.truncated ? 1 : 0) | (f.cut ? 2 : 0) | (f.unsure ? 4 : 0), unsigned(f.dtcs.size()));
        out += line;
        for (size_t i = 0; i < f.dtcs.size(); ++i) {
            const char* text = "";
            if (texts) {
                const DtcTexts::const_iterator it = texts->find(dtcKey(p.faults[u].unit, f.dtcs[i].code));
                if (it != texts->end()) text = it->second.c_str();
            }
            snprintf(line, sizeof line, *text ? "D %06X %02X %s\n" : "D %06X %02X\n", f.dtcs[i].code & 0xFFFFFF,
                     f.dtcs[i].status & 0xFF, text);
            out += line;
        }
    }
    return out;
}

inline std::string formatIdentity(unsigned unit, const Identity& id, const std::string& profile) {
    static const char* states[] = {"waiting", "known", "noindex", "silent"};
    char line[160];
    snprintf(line, sizeof line, "I1 %02X %s %06X %s %s\n", unit, states[id.state], id.index & 0xFFFFFF,
             id.entry ? id.entry->sgbd.c_str() : "-", profile.c_str());
    return line;
}

}

#endif
