// SPDX-License-Identifier: GPL-3.0-only
// Fault codes: UDS ReadDTCInformation, sub-function 02 (report DTC by status mask), read only.
//   request  19 02 <mask>
//   answer   59 02 <availability mask> { <dtc hi> <dtc mid> <dtc lo> <status> } ...
// BMW shows a fault code as the three DTC bytes in hex, e.g. 120308. Status bits are ISO 14229-1.
// None of the NBT projects read fault codes yet, so this request has not gone through the head unit's tunnel on any car.
#ifndef NBT_DASH_CORE_DTC_HPP
#define NBT_DASH_CORE_DTC_HPP

#include "core/tunnel.hpp"
#include <stdio.h>

namespace dash {

enum DtcStatus {
    kTestFailed = 0x01,             // failing right now ("active")
    kFailedThisCycle = 0x02,
    kPendingDtc = 0x04,
    kConfirmed = 0x08,              // stored in fault memory
    kNotCompletedSinceClear = 0x10,
    kFailedSinceClear = 0x20,
    kNotCompletedThisCycle = 0x40,
    kWarningLamp = 0x80
};

// pending + confirmed: what a workshop tester lists. Configurable in the profile; whether BMW's EDIABAS uses the same
// mask for FS_LESEN on these units is not checked.
enum { kDefaultDtcMask = 0x0C, kMaxDtcs = 64 };

struct Dtc {
    unsigned code;    // 24 bits
    unsigned status;  // ISO 14229 status byte
    Dtc() : code(0), status(0) {}
    Dtc(unsigned c, unsigned s) : code(c), status(s) {}
    bool active() const { return (status & kTestFailed) != 0; }
    bool stored() const { return (status & kConfirmed) != 0; }
    bool pending() const { return (status & kPendingDtc) != 0; }
    bool lamp() const { return (status & kWarningLamp) != 0; }
};

inline Bytes dtcRequest(unsigned mask) {
    Bytes uds(3);
    uds[0] = 0x19; uds[1] = 0x02; uds[2] = uint8_t(mask);
    return uds;
}

// false when the answer does not start 59 02 <mask>. At most kMaxDtcs are kept (`truncated` says more came). A reply
// that ends inside a record (cut on the way, as the Evo projects and Kammelleon's reader allow for) keeps its whole
// records and sets `cut`, so a short list is never shown as complete.
inline bool parseDtcs(const Bytes& uds, std::vector<Dtc>& out, bool& truncated, bool& cut) {
    out.clear();
    truncated = cut = false;
    if (uds.size() < 3 || uds[0] != 0x59 || uds[1] != 0x02) return false;
    cut = (uds.size() - 3) % 4 != 0;
    for (size_t i = 3; i + 4 <= uds.size(); i += 4) {
        const unsigned code = (unsigned(uds[i]) << 16) | (unsigned(uds[i + 1]) << 8) | uds[i + 2];
        if (!code) continue;  // 000000 is padding on some units
        if (out.size() >= size_t(kMaxDtcs)) { truncated = true; break; }
        out.push_back(Dtc(code, uds[i + 3]));
    }
    return true;
}

inline bool parseDtcs(const Bytes& uds, std::vector<Dtc>& out, bool& truncated) {
    bool cut;
    return parseDtcs(uds, out, truncated, cut) && !cut;
}

// "120308"
inline void formatCode(unsigned code, char (&text)[7]) { snprintf(text, sizeof text, "%06X", code & 0xFFFFFF); }

}

#endif
