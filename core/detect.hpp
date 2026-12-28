// SPDX-License-Identifier: GPL-3.0-only
// Which car is this? Every F-series engine and gearbox unit answers 22 F150 with a three-byte index that BMW's own
// table (T_GRTB.PRG, group files G_MOTOR and G_GETRIEBE) maps to the name of the unit's description file (SGBD),
// for example 0F1EF0 = D73N57E0, the N57 DDE of an F15. The app reads that index from 0x12 and 0x18 once when the
// page opens, looks it up in profiles/index.cfg and loads the engine's and the gearbox's value files.
//
// 22 F150 was answered on cars over the Ethernet gateway (an F32 435d DDE: 0F1F70; an F20 M140i 8-speed gearbox:
// 0F14B8), reported in CalgonDD/Custom-ID6-Apps issue 78 and inotbarnacle/iDriveDeck. Through the original NBT's
// MOST tunnel it has not been tried.
//
// profiles/index.cfg:   sgbd <unit> <index> <SGBD name> <profile file or ->
// car.cfg (optional):   engine auto|<profile file>      gearbox auto|<profile file>
#ifndef NBT_DASH_CORE_DETECT_HPP
#define NBT_DASH_CORE_DETECT_HPP

#include "core/reader.hpp"
#include <string>

namespace dash {

enum { kEngine = 0x12, kGearbox = 0x18, kIdentityPeriodMs = 3600000 };

struct CatalogEntry {
    unsigned unit, index;
    std::string sgbd, profile;   // profile "-" = known unit, no value file yet
};

struct Catalog {
    std::vector<CatalogEntry> entries;

    bool parseLine(const char* line) {
        char word[8] = {0}, sgbd[24] = {0}, profile[64] = {0};
        unsigned unit, index;
        if (sscanf(line, " %7s", word) != 1 || word[0] == '#') return true;
        if (strcmp(word, "sgbd") || sscanf(line, " sgbd %x %x %23s %63s", &unit, &index, sgbd, profile) != 4 ||
            !unit || unit > 0xFF || !index || index > 0xFFFFFF) return false;
        for (const char* c = profile; *c; ++c)   // a plain file name next to index.cfg, nothing else
            if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '-' || *c == '.' || *c == '_'))
                return false;
        if (find(unit, index)) return false;
        CatalogEntry e;
        e.unit = unit; e.index = index; e.sgbd = sgbd; e.profile = profile;
        entries.push_back(e);
        return true;
    }

    bool load(const char* path) {
        entries.clear();
        FILE* f = fopen(path, "r");
        if (!f) return false;
        char line[256];
        bool ok = true;
        while (ok && fgets(line, sizeof line, f)) ok = parseLine(line);
        fclose(f);
        if (!ok) entries.clear();
        return ok;
    }

    const CatalogEntry* find(unsigned unit, unsigned index) const {
        for (size_t i = 0; i < entries.size(); ++i)
            if (entries[i].unit == unit && entries[i].index == index) return &entries[i];
        return 0;
    }
};

// the two identity reads, as a profile the ordinary reader runs
inline Profile identityProfile() {
    Profile p;
    p.parseLine("value id_engine 12 direct F150 0 3 u 1 0 0 16777215 3600000");
    p.parseLine("value id_gearbox 18 direct F150 0 3 u 1 0 0 16777215 3600000");
    return p;
}

struct Identity {
    enum State { kWaiting, kKnown, kNoIndex, kSilent } state;   // kNoIndex: answered but refused F150
    unsigned index;
    const CatalogEntry* entry;   // null when the index is not in the catalog
    Identity() : state(kWaiting), index(0), entry(0) {}
};

// what the identity run found for one unit (value 0 = engine, 1 = gearbox)
inline Identity identify(const Reader& r, unsigned value, unsigned unit, const Catalog& catalog) {
    Identity id;
    const ValueState& v = r.value(value);
    if (v.time_ms) {
        id.state = Identity::kKnown;
        id.index = v.raw;
        id.entry = catalog.find(unit, v.raw);
    } else if (r.silent(unit)) id.state = Identity::kSilent;
    else if (v.failures) id.state = Identity::kNoIndex;
    return id;
}

inline bool settled(const Identity& id) { return id.state != Identity::kWaiting; }

// the value file for one unit: the user's choice in car.cfg wins, then the catalog, then the generic file
inline std::string choose(const std::string& forced, const Identity& id, const char* generic) {
    if (!forced.empty() && forced != "auto") return forced;
    if (id.entry && id.entry->profile != "-") return id.entry->profile;
    return generic;
}

// car.cfg: "engine <file>" and "gearbox <file>", each optional
inline void loadCarConfig(const char* path, std::string& engine, std::string& gearbox) {
    engine = gearbox = "auto";
    FILE* f = fopen(path, "r");
    if (!f) return;
    char line[160], key[16], value[64];
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, " %15s %63s", key, value) != 2 || key[0] == '#') continue;
        if (!strcmp(key, "engine")) engine = value;
        else if (!strcmp(key, "gearbox")) gearbox = value;
    }
    fclose(f);
}

}

#endif
