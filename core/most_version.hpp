// SPDX-License-Identifier: GPL-3.0-only
// The minor version of the MOST server interface (MOSTSubSystemIntel.DSYSMOSTServer 4.x) both apps ask for.
//
// 4.3, as valinet's nbt-aacp since 2026-12-25 (commit b518eee): BMW's service broker gives a client any server of the
// same major version whose minor is not below the asked one. Most cars have 4.4; on a 2013 F31 (NBT 001.020.022) 4.4
// never attaches and 4.0 to 4.3 do (nbt-android-auto issue 203). A lower one an earlier start of NBT Dash's reader
// found is kept in /fs/ram3/nbtdash-most-minor, one digit.
#ifndef CORE_MOST_VERSION_HPP
#define CORE_MOST_VERSION_HPP

namespace dash {

enum { kMostMinor = 3, kMostMinorHighest = 4 };

// the file's first character, or anything else (no file) for the usual version
inline int mostMinorFrom(int c) { return c >= '0' && c <= '0' + kMostMinorHighest ? c - '0' : int(kMostMinor); }
// after a registration that was never answered: the next lower one, after 4.0 the highest
inline int nextMostMinor(int minor) { return minor > 0 ? minor - 1 : int(kMostMinorHighest); }

}

#endif
