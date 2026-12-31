// SPDX-License-Identifier: GPL-3.0-only
// What nbt_hud is doing, as one number in its status line (code=N), for the iDrive page's state line.
// The page shows code 0 when the status line is missing or has not changed for 6 s.
#ifndef APPS_NBT_HUD_CODES_HPP
#define APPS_NBT_HUD_CODES_HPP
namespace hud {
enum Code {
    kCodeNotRunning = 0, kCodeStarting, kCodeListening, kCodeDrawing, kCodePhone, kCodeOthers, kCodeNoRpm,
    kCodeRpmStale, kCodeRefused, kCodeNoLink, kCodeStopped, kCodeHmiDown, kCodeNoAnswer, kCodeHudOff, kCodeCount
};
// the bar's and the drawn gear's confirmation, as confirm=N in the same line, for HUD settings > Config
enum Confirm { kConfirmOff = 0, kConfirmChosen, kConfirmNeeded };   // needed: the cluster refused them without it
}
#endif
