// SPDX-License-Identifier: GPL-3.0-only
// The minor version of the MOST server interface (MOSTSubSystemIntel.DSYSMOSTServer 4.x) to ask for.
//
// 4.3, as valinet's nbt-aacp since 2026-12-25 (commit b518eee): BMW's service broker gives a client any server of the
// same major version whose minor is not below the asked one. Most cars have 4.4; on a 2013 F31 (NBT 001.020.022) 4.4
// never attaches and 4.0 to 4.3 do (nbt-android-auto issue 203).
#ifndef CORE_MOST_VERSION_HPP
#define CORE_MOST_VERSION_HPP

namespace dash {

enum { kMostMinor = 3 };

}

#endif
