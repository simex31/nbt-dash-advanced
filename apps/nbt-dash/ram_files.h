// SPDX-License-Identifier: GPL-3.0-only
// NBT Dash's files: the install folder on flash and the small RAM files the page and its reader swap (/fs/ram3)
#ifndef APPS_NBT_DASH_RAM_FILES_H
#define APPS_NBT_DASH_RAM_FILES_H
#define NBTDASH_HOME "/var/opt/hmi/data/rw/Plugins/NbtDash"
#define RAM3_NBTDASH_WANT "/fs/ram3/nbtdash-want"
#define RAM3_NBTDASH_VALUES "/fs/ram3/nbtdash-values"
#define RAM3_NBTDASH_FAULTS "/fs/ram3/nbtdash-faults"
#define RAM3_NBTDASH_CAR "/fs/ram3/nbtdash-car"
#define RAM3_NBTDASH_LOADED "/fs/ram3/nbtdash-loaded"
#define RAM3_NBTDASH_PAGE_LOG "/fs/ram3/nbtdash-page.log"
#define RAM3_NBTDASH_READER_LOG "/fs/ram3/nbtdash-reader.log"
#define RAM3_NBTDASH_READER_OUT "/fs/ram3/nbtdash-reader.out"   // its stdout and stderr, cut at 256 KB on each start
#define RAM3_NBTDASH_RESTART "/fs/ram3/nbtdash-restart"     // Settings > Developer: the reader ends, the page starts it again
#define RAM3_NBTDASH_REBOOT_LOG "/fs/ram3/nbtdash-reboot.log" // Settings > Developer > Reboot: nbt_reset's output
#define NBTDASH_SETTINGS NBTDASH_HOME "/settings"            // Settings > Dashboard: the values switched off
#define NBTDASH_VERSION NBTDASH_HOME "/version"              // written by the installer
#define NBTDASH_BUILD NBTDASH_HOME "/build-id"               // written by the build: commit and date
#endif
