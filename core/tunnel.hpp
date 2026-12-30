// SPDX-License-Identifier: GPL-3.0-only
// The head unit's diagnostic tunnel: how a UDS request to one control unit is wrapped, and how the answer comes back.
//
// Frame layout as used by cosminr86/f10-idrive-dashboard (apps/car-f10/reader/metrics.hpp), which read DDE 0x12,
// EGS 0x18 and RDC 0x20 this way on a 2014 F10 with original NBT:
//   request  63 F0 31 01 0F 0B <unit> <len hi> <len lo> <uds ...>      MOST FBlock 6, instance F0, function 050
//   answer   F0 63 71 01 0F 0B <unit> <len hi> <len lo> <uds ...>
//   refusal  F0 63 7F 31 <nrc>                                          the head unit itself refuses; nrc 78 =
//                                                                       "pending" from the head unit (myNBT handles it so)
// Reading this as RoutineControl 0F0B on the head unit that forwards the inner request is an inference.
#ifndef NBT_DASH_CORE_TUNNEL_HPP
#define NBT_DASH_CORE_TUNNEL_HPP

#include <stddef.h>
#include <stdint.h>
#include <vector>

namespace dash {

typedef std::vector<uint8_t> Bytes;

enum { kMaxUds = 1024 };

inline unsigned be16(const uint8_t* p) { return (unsigned(p[0]) << 8) | p[1]; }

// Only these requests may ever leave the app. Everything else, in particular ClearDiagnosticInformation (0x14),
// session changes (0x10), writes (0x2E), routines (0x31), resets (0x11) and IO control (0x2F), is refused here.
//   22 xx xx [..]        ReadDataByIdentifier (22 F150 asks a unit which BMW SGBD describes it)
//   01 pp                OBD-II mode 01, one standard PID (engine unit only; read only by definition)
//   19 02 mm             ReadDTCInformation, report DTC by status mask
//   2C 03 F3 03          clear the temporary dynamic identifier F303 (ISTA's way of reading an N47 DDE)
//   2C 01 F3 03 ...      define F303 from one field of a source identifier (volatile, gone at ignition off)
inline bool allowed(const uint8_t* uds, size_t size) {
    if (!uds || !size || size > kMaxUds) return false;
    switch (uds[0]) {
        case 0x22: return size >= 3 && (size - 1) % 2 == 0;
        case 0x01: return size == 2;
        case 0x19: return size == 3 && uds[1] == 0x02;
        case 0x2C:
            if (size == 4 && uds[1] == 0x03) return be16(uds + 2) == 0xF303;
            return size == 8 && uds[1] == 0x01 && be16(uds + 2) == 0xF303 && uds[6] != 0 && uds[7] != 0;   // position (from 1) and size
        default: return false;
    }
}
inline bool allowed(const Bytes& uds) { return !uds.empty() && allowed(&uds[0], uds.size()); }

// an empty result means "do not send"
inline Bytes wrap(unsigned unit, const Bytes& uds) {
    if (unit == 0 || unit > 0xFF || !allowed(uds)) return Bytes();
    const uint8_t head[9] = {0x63, 0xF0, 0x31, 0x01, 0x0F, 0x0B, uint8_t(unit),
                             uint8_t(uds.size() >> 8), uint8_t(uds.size())};
    Bytes out(head, head + sizeof head);
    out.insert(out.end(), uds.begin(), uds.end());
    return out;
}

struct Answer {
    enum Kind { kBad, kHuRefusal, kReply } kind;
    unsigned unit, nrc;   // nrc: only for kHuRefusal
    Bytes uds;            // only for kReply
    Answer() : kind(kBad), unit(0), nrc(0) {}
};

inline Answer unwrap(const uint8_t* p, size_t size) {
    Answer a;
    if (!p || size < 5 || be16(p) != 0xF063) return a;
    if (size == 5 && p[2] == 0x7F && p[3] == 0x31) { a.kind = Answer::kHuRefusal; a.nrc = p[4]; return a; }
    if (size < 10 || p[2] != 0x71 || p[3] != 0x01 || be16(p + 4) != 0x0F0B) return a;
    const unsigned count = be16(p + 7);
    if (!count || count > kMaxUds || size - 9 != count) return a;
    a.kind = Answer::kReply;
    a.unit = p[6];
    a.uds.assign(p + 9, p + size);
    return a;
}

// what the inner UDS answer says about a request with service id `sid`
enum Outcome { kMalformed, kPositive, kPending, kNegative };

inline Outcome classify(unsigned sid, const Bytes& uds, unsigned& nrc) {
    nrc = 0;
    if (uds.empty()) return kMalformed;
    if (uds[0] == 0x7F) {
        if (uds.size() != 3 || uds[1] != sid) return kMalformed;
        nrc = uds[2];
        return nrc == 0x78 ? kPending : kNegative;
    }
    return uds[0] == ((sid + 0x40) & 0xFF) ? kPositive : kMalformed;
}

// the ISO 14229-1 name of a negative response code, for the logs
inline const char* nrcName(unsigned nrc) {
    switch (nrc) {
        case 0x10: return "generalReject";
        case 0x11: return "serviceNotSupported";
        case 0x12: return "subFunctionNotSupported";
        case 0x13: return "incorrectMessageLength";
        case 0x14: return "responseTooLong";
        case 0x21: return "busyRepeatRequest";
        case 0x22: return "conditionsNotCorrect";
        case 0x24: return "requestSequenceError";
        case 0x25: return "noResponseFromSubnetComponent";
        case 0x31: return "requestOutOfRange";
        case 0x33: return "securityAccessDenied";
        case 0x78: return "responsePending";
        case 0x7E: return "subFunctionNotSupportedInActiveSession";
        case 0x7F: return "serviceNotSupportedInActiveSession";
        default: return "other";
    }
}

}

#endif
