// SPDX-License-Identifier: GPL-3.0-only
// Fault code descriptions for the head unit's fault list: the reader looks up the codes of a scan in dtc-texts.txt (the
// engine and gearbox part of myNBT-iD4-Apps 1.3.0's table, installer/dtc-texts.txt) and writes each description into
// the fault record, so the page inside iDrive never opens the 700 KB table. Same idea as myNBT 1.3's fault reader.
//
//   dtc-texts.txt:   C <unit hex>[,<unit hex>...] <code hex6>|<description>      (other lines are ignored)
//
// The file is read once per scan, line by line, and only the codes of that scan are kept. A description is cut to
// kDtcTextMax bytes and to printable ASCII without '|', so it fits one record line.
#ifndef NBT_DASH_CORE_DTCTEXT_HPP
#define NBT_DASH_CORE_DTCTEXT_HPP

#include <map>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>

namespace dash {

enum { kDtcTextMax = 96 };

typedef std::map<unsigned long, std::string> DtcTexts;   // key: unit << 24 | code

inline unsigned long dtcKey(unsigned unit, unsigned code) {
    return ((unsigned long)(unit & 0xFF) << 24) | (code & 0xFFFFFF);
}

// printable ASCII only, single spaces, at most kDtcTextMax bytes
inline std::string cleanText(const char* text) {
    std::string out;
    bool space = false;
    for (const char* c = text; *c && out.size() < size_t(kDtcTextMax); ++c) {
        const bool printable = *c >= ' ' && *c <= '~' && *c != '|';
        if (!printable || *c == ' ') { space = !out.empty(); continue; }
        if (space) {
            if (out.size() + 1 >= size_t(kDtcTextMax)) break;   // no room for the next word: do not glue it on
            out += ' ';
        }
        space = false;
        out += *c;
    }
    return out;
}

// fills texts for the wanted keys (their values are replaced); returns false when the file cannot be read. The first
// line for a code wins, as in the PC app (installer/faulttexts.py)
inline bool lookupTexts(const char* path, DtcTexts& texts) {
    FILE* f = fopen(path, "r");
    if (!f) return false;
    for (DtcTexts::iterator it = texts.begin(); it != texts.end(); ++it) it->second.clear();
    std::map<unsigned long, bool> found;
    size_t left = texts.size();
    char line[512];
    while (left && fgets(line, sizeof line, f)) {
        if (line[0] != 'C' || line[1] != ' ') continue;
        char* bar = strchr(line, '|');
        if (!bar) continue;
        *bar = 0;
        char units[64], code[16];
        if (sscanf(line + 2, "%63s %15s", units, code) != 2 || strlen(code) != 6) continue;
        char* end = 0;
        const unsigned long value = strtoul(code, &end, 16);
        if (*end) continue;
        char* text = bar + 1;
        text[strcspn(text, "\r\n")] = 0;
        char* rest = 0;
        for (char* unit = strtok_r(units, ",", &rest); unit; unit = strtok_r(0, ",", &rest)) {
            const unsigned long u = strtoul(unit, &end, 16);
            if (*end || u > 0xFF) continue;
            const unsigned long key = dtcKey(unsigned(u), unsigned(value));
            DtcTexts::iterator it = texts.find(key);
            if (it == texts.end() || found[key]) continue;
            found[key] = true;
            it->second = cleanText(text);
            --left;
        }
    }
    fclose(f);
    return true;
}

}

#endif
