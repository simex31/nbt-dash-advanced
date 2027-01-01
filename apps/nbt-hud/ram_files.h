// SPDX-License-Identifier: GPL-3.0-only
// nbt-hud's files: the install folder on flash, next to NBT Dash's, and its small files in RAM (/fs/ram3)
#ifndef APPS_NBT_HUD_RAM_FILES_H
#define APPS_NBT_HUD_RAM_FILES_H
#define NBTHUD_HOME "/var/opt/hmi/data/rw/Plugins/NbtHud"
#define NBTHUD_DRAW NBTHUD_HOME "/draw"          // the HUD rpm is switched on (the page's button, or the installer)
#define NBTHUD_BAR_ACK NBTHUD_HOME "/bar-ack"    // the bar with confirmation (the page's HUD settings > Config)
#define NBTHUD_GEAR NBTHUD_HOME "/gear"          // the gear in the HUD: A, B, C or D, no file: none (HUD settings > Config)
#define NBTHUD_BAR_RPM NBTHUD_HOME "/bar-rpm"    // a full bar's rpm, 6000 to 8000 (HUD settings > Bar max rpm)
#define NBTHUD_LEVER NBTHUD_HOME "/lever"        // D, S or M with the gear (HUD settings > Config), off without the file
#define NBTHUD_CLUSTER NBTHUD_HOME "/cluster"    // the cluster as last recognised (cluster.hpp), written by the service
// left by the installer in place of an older version's draw-proven: this car was drawn on as a 6WA-full before clusters were
// asked. It proves nothing to the draw guard; it goes once the cluster is known
#define NBTHUD_DRAWN_BEFORE NBTHUD_HOME "/drawn-before"
#define NBTHUD_OPTIONS NBTHUD_HOME "/options"    // more options for the service, one line (apps/nbt-hud/README.md)
// the draw guard (draw_guard.hpp): drawing into the HUD not proven yet in this install, and proven
#define NBTHUD_DRAW_ATTEMPT NBTHUD_HOME "/draw-attempt"
#define NBTHUD_DRAW_PROVEN NBTHUD_HOME "/draw-proven"
// the same for the drawn gear (design B)
#define NBTHUD_GEAR_ATTEMPT NBTHUD_HOME "/gear-attempt"
#define NBTHUD_GEAR_PROVEN NBTHUD_HOME "/gear-proven"
// and for the rpm dial (design C)
#define NBTHUD_DIAL_ATTEMPT NBTHUD_HOME "/dial-attempt"
#define NBTHUD_DIAL_PROVEN NBTHUD_HOME "/dial-proven"
// and for Sport (design D)
#define NBTHUD_SPORT_ATTEMPT NBTHUD_HOME "/sport-attempt"
#define NBTHUD_SPORT_PROVEN NBTHUD_HOME "/sport-proven"
#define RAM3_NBTHUD_LOADED "/fs/ram3/nbthud-loaded"
#define RAM3_NBTHUD_LAUNCHED "/fs/ram3/nbthud-launched"   // the service was started in this boot
#define RAM3_NBTHUD_PAGE_LOG "/fs/ram3/nbthud-page.log"
#define RAM3_NBTHUD_GEAR "/fs/ram3/nbthud-gear"          // iDrive's driving.gear, written by the plugin at each change
#define RAM3_NBTHUD_MODE "/fs/ram3/nbthud-mode"          // iDrive's driving.mode, written by the plugin at each change
#define RAM3_NBTHUD_LEVER "/fs/ram3/nbthud-lever"        // what the gearbox said (lever.hpp), written by nbt_hud --lever
#define RAM3_NBTHUD_LEVER_ASK "/fs/ram3/nbthud-lever-ask" // the service wants to know it: when it last did
#define RAM3_NBTHUD_LEVER_LOG "/fs/ram3/nbthud-lever.log"
#define RAM3_NBTHUD_LEVER_LOCK "/fs/ram3/nbthud-lever.lock"
#define RAM3_NBTHUD_AREA "/fs/ram3/nbthud-area"          // and 1, 2, 3 or 4: ticked in HUD settings > Area test
#define RAM3_NBTHUD_NAV "/fs/ram3/nbthud-nav"            // ticked in HUD settings > Navigation log
#define RAM3_NBTHUD_NAV_LOG "/fs/ram3/nbthud-nav.log"
#define RAM3_NBTHUD_LOG "/fs/ram3/nbthud.log"
#define RAM3_NBTHUD_OUT "/fs/ram3/nbthud.out"             // the service's stdout and stderr, cut at 256 KB on each start
#define RAM3_NBTHUD_STATUS "/fs/ram3/nbthud-status"
#define RAM3_NBTHUD_STOP "/fs/ram3/nbthud-stop"
#define RAM3_NBTHUD_LOCK "/fs/ram3/nbthud.lock"
#endif
