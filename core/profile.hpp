// SPDX-License-Identifier: GPL-3.0-only
// What the reader asks the car for, loaded from a small text file (profiles/*.cfg), so another engine or gearbox
// needs a new file, not new code. Do not guess identifiers: a DID that is not known stays out of the file.
//
//   value  <key> <unit> <direct|dyn|obd> <did> <first> <bytes> <u|s> <mul> <add> <min> <max> <period_ms> [trust]
//   faults <unit> <mask> <name>
//
// value: the physical value is raw * mul + add, where raw is <bytes> big-endian bytes starting at <first> in the data
//        after 62 <did>. "dyn" reads the field the way ISTA reads an N47 DDE: 2C 03 F303, 2C 01 F303 <did> <first+1>
//        <bytes>, 22 F303. "obd" sends the standard OBD-II request 01 <did> (did is the PID, 00..FF) and takes the
//        data after 41 <pid>. Values outside min..max are dropped.
// A car's profile is usually two files, its engine's and its gearbox's, loaded one after the other (append()).
// trust: how sure the identifier is for this unit family: car (read on a car and compared), shown (read on a car),
//        code (in another project's code), table (BMW's SGBD tables), std (SAE J1979 standard PID), guess (taken from a
//        sibling unit, never looked up for this one). Default table. The page marks values below "shown".
// faults: one ReadDTCInformation 19 02 <mask> to that unit when the fault page asks for a scan.
#ifndef NBT_DASH_CORE_PROFILE_HPP
#define NBT_DASH_CORE_PROFILE_HPP

#include "core/tunnel.hpp"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace dash {

enum { kMaxValues = 16, kMaxFaultUnits = 4, kKeyLen = 24 };
enum Trust { kTrustGuess, kTrustStd, kTrustTable, kTrustCode, kTrustShown, kTrustCar };

inline int trustOf(const char* word) {
    static const char* names[] = {"guess", "std", "table", "code", "shown", "car"};
    for (int i = 0; i < 6; ++i) if (!strcmp(word, names[i])) return i;
    return -1;
}

struct ValueDef {
    char key[kKeyLen];
    unsigned unit, did, first, bytes, period_ms;
    bool dynamic, obd, is_signed;
    double mul, add, min, max;
    int trust;
    ValueDef() : unit(0), did(0), first(0), bytes(0), period_ms(0), dynamic(false), obd(false), is_signed(false),
                 mul(1), add(0), min(0), max(0), trust(kTrustTable) { key[0] = 0; }

    // tenths of the physical unit; false when the field is missing or outside min..max
    bool decode(const uint8_t* data, size_t size, int& tenths, unsigned& raw) const {
        if (first + bytes > size || !bytes || bytes > 4) return false;
        // SAE J1979: the diesel PIDs 7A, 7C and 8B start with a byte of what the unit supports; bit 0 covers the field
        // after it (bank 1 pressure, bank 1 inlet temperature, regeneration status). Without it the bytes say nothing
        if (obd && first == 1 && (did == 0x7A || did == 0x7C || did == 0x8B) && !(data[0] & 1)) return false;
        unsigned long r = 0;
        for (unsigned i = 0; i < bytes; ++i) r = (r << 8) | data[first + i];
        double x = double(r);
        if (is_signed && bytes < 4 && (r & (1UL << (8 * bytes - 1)))) x -= double(1UL << (8 * bytes));
        if (is_signed && bytes == 4) x = double(int32_t(uint32_t(r)));
        const double v = x * mul + add;
        raw = unsigned(r);   // also of a value outside its range, for the log
        if (v < min || v > max) return false;
        tenths = int(v >= 0 ? v * 10 + 0.5 : v * 10 - 0.5);
        return true;
    }
};

struct FaultUnit {
    unsigned unit, mask;
    char name[kKeyLen];
    FaultUnit() : unit(0), mask(0) { name[0] = 0; }
};

struct Profile {
    ValueDef values[kMaxValues];
    FaultUnit faults[kMaxFaultUnits];
    unsigned value_count, fault_count;
    Profile() : value_count(0), fault_count(0) {}

    int find(const char* key) const {
        for (unsigned i = 0; i < value_count; ++i) if (!strcmp(values[i].key, key)) return int(i);
        return -1;
    }

    // one line; returns false on a line that does not parse (blank lines and comments are fine)
    bool parseLine(const char* line) {
        char word[16] = {0};
        if (sscanf(line, " %15s", word) != 1 || word[0] == '#') return true;
        if (!strcmp(word, "value")) {
            if (value_count >= unsigned(kMaxValues)) return false;
            ValueDef d;
            char method[8] = {0}, sign[4] = {0}, trust[8] = {0}, extra[4] = {0};
            unsigned unit, did, first, bytes, period;
            const int n = sscanf(line, " value %23s %x %7s %x %u %u %3s %lf %lf %lf %lf %u %7s %3s", d.key, &unit, method,
                                 &did, &first, &bytes, sign, &d.mul, &d.add, &d.min, &d.max, &period, trust, extra);
            if (n != 12 && n != 13) return false;
            if (n == 13) { d.trust = trustOf(trust); if (d.trust < 0) return false; }
            if (!unit || unit > 0xFF || !did || did > 0xFFFF || !bytes || bytes > 4 || first > 64 ||
                period < 250) return false;
            // written so that NaN fails too; tenths of min..max must fit an int
            if (!(d.min < d.max && d.min >= -2e8 && d.max <= 2e8 && d.mul >= -1e9 && d.mul <= 1e9 &&
                  d.add >= -1e9 && d.add <= 1e9)) return false;
            if (strcmp(method, "direct") && strcmp(method, "dyn") && strcmp(method, "obd")) return false;
            if (!strcmp(method, "obd") && did > 0xFF) return false;
            if (strcmp(sign, "u") && strcmp(sign, "s")) return false;
            if (find(d.key) >= 0) return false;
            d.unit = unit; d.did = did; d.first = first; d.bytes = bytes; d.period_ms = period;
            d.dynamic = !strcmp(method, "dyn");
            d.obd = !strcmp(method, "obd");
            d.is_signed = !strcmp(sign, "s");
            values[value_count++] = d;
            return true;
        }
        if (!strcmp(word, "faults")) {
            if (fault_count >= unsigned(kMaxFaultUnits)) return false;
            FaultUnit f;
            unsigned unit, mask;
            char extra[4] = {0};
            if (sscanf(line, " faults %x %x %23s %3s", &unit, &mask, f.name, extra) != 3 || !unit || unit > 0xFF ||
                !mask || mask > 0xFF) return false;
            for (unsigned i = 0; i < fault_count; ++i) if (faults[i].unit == unit) return false;
            f.unit = unit; f.mask = mask;
            faults[fault_count++] = f;
            return true;
        }
        return false;
    }

    bool load(const char* path) {
        *this = Profile();
        return append(path);
    }

    // adds a second file (the gearbox after the engine); on any error the whole profile is emptied
    bool append(const char* path) {
        FILE* f = fopen(path, "r");
        if (!f) { *this = Profile(); return false; }
        char line[256];
        bool ok = true;
        while (ok && fgets(line, sizeof line, f)) ok = parseLine(line);
        fclose(f);
        if (!ok) *this = Profile();
        return ok;
    }

    bool hasFaultUnit(unsigned unit) const {
        for (unsigned i = 0; i < fault_count; ++i) if (faults[i].unit == unit) return true;
        return false;
    }
};

}

#endif
