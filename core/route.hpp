// SPDX-License-Identifier: GPL-3.0-only
// Where the tunnel is, and which MOST messages are ours. Pure functions; the head-unit transport calls them.
//
// Car-learned facts behind these rules (see docs/FINDINGS.md):
//   - the tunnel's MOST address comes from the registry attribute (0xC0000001: u32 count, then u16 address,
//     u16 FBlock<<8|instance per entry) and changes with every iDrive start, so it is read again on every attach
//     (nbt-aacp nbt_hwvideo.cpp, F10, 2026-11-07)
//   - an address of 0, FFFF, or two different addresses for 06F0 means "do not use the tunnel" (myNBT route.hpp)
//   - replies for another client of the tunnel reach us too; only frames addressed to our own device id count
//     (myNBT 75d32778), and only op 0xC (result) from the tunnel's address on 06/F0/050
#ifndef NBT_DASH_CORE_ROUTE_HPP
#define NBT_DASH_CORE_ROUTE_HPP

#include <stddef.h>
#include <stdint.h>

namespace dash {

enum { kTunnelBlock = 0x06, kTunnelInst = 0xF0, kTunnelFkt = 0x050, kTunnelKey = (kTunnelBlock << 8) | kTunnelInst,
       kOpResult = 0xC };

inline unsigned le16(const uint8_t* p) { return unsigned(p[0]) | (unsigned(p[1]) << 8); }
inline unsigned long le32(const uint8_t* p) {
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) | ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

enum RegistryResult { kRegistryBad, kRegistryNoTunnel, kRegistryAmbiguous, kRegistryFound };

// the tunnel's address from one registry attribute
inline RegistryResult tunnelAddress(const uint8_t* p, size_t size, unsigned& address) {
    address = 0;
    if (!p || size < 4 || (size - 4) % 4 || le32(p) != (size - 4) / 4) return kRegistryBad;
    for (size_t i = 4; i < size; i += 4) {
        if (le16(p + i + 2) != unsigned(kTunnelKey)) continue;
        const unsigned a = le16(p + i);
        if (!a) continue;
        if (a == 0xFFFF || (address && a != address)) { address = 0; return kRegistryAmbiguous; }
        address = a;
    }
    return address ? kRegistryFound : kRegistryNoTunnel;
}

struct Envelope {
    unsigned src, dst, fblock, inst, fkt, op;
};

// a message the reader may look at: from the tunnel, to us, a result on 06/F0/050
inline bool ours(const Envelope& m, unsigned tunnel, unsigned device) {
    return tunnel && device && m.src == tunnel && m.dst == device && m.op == unsigned(kOpResult) &&
           m.fblock == unsigned(kTunnelBlock) && m.inst == unsigned(kTunnelInst) && m.fkt == unsigned(kTunnelFkt);
}

}

#endif
