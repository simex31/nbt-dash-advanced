// SPDX-License-Identifier: GPL-3.0-only
// What nbt_hud is doing, as one number in its status line (code=N), for the iDrive page's state line.
// The page shows code 0 when the status line is missing or has not changed for 6 s.
#ifndef APPS_NBT_HUD_CODES_HPP
#define APPS_NBT_HUD_CODES_HPP
namespace hud {
enum Code {
    kCodeNotRunning = 0, kCodeStarting, kCodeListening, kCodeDrawing, kCodePhone, kCodeOthers, kCodeNoRpm,
    kCodeRpmStale, kCodeRefused, kCodeNoLink, kCodeStopped, kCodeHmiDown, kCodeNoAnswer, kCodeHudOff,
    kCodeAsking, kCodeNoCluster, kCodeNoHud, kCodeNotSaved, kCodeInCluster, kCodeCount
};
// the cluster, as cluster=N asked=N hud=N in the same line, for HUD settings: its type (cluster.hpp finds it), whether it was
// asked in this start, and what is known of its HUD
enum ClusterType {
    kClusterUnknown = 0,
    k6waFull = 1,             // one display under both dials: F10, F11, F15, F25
    k6waFullOther = 2,        // its function list, but the 6WA-extended's fields and the bar on 0B: an F15 made for China
    k6waExtended = 3,         // the display in the right half, with a HUD
    k6waExtendedNoHud = 4,
    k6wb = 5,                 // the whole cluster one display, with a HUD of its own terminal
    k6wbNoHud = 6,
    kClusterTypes = 7
};

inline bool hasHud(ClusterType t) { return t == k6waFull || t == k6waFullOther || t == k6waExtended || t == k6wb; }
enum Asked { kAskedNot = 0, kAskedNow, kAskedKnown, kAskedNoAnswer };
enum HudSeen { kHudNotSaid = 0, kHudOn, kHudOff, kHudNone, kHudInCluster };   // in the cluster: the guidance's place, not the HUD
// the bar's and the drawn gear's confirmation, as confirm=N, for HUD settings > Config
enum Confirm { kConfirmOff = 0, kConfirmChosen, kConfirmNeeded };   // needed: the cluster refused them without it
}
#endif
