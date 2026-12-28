// SPDX-License-Identifier: GPL-3.0-only
// NBT Dash: the iDrive plugin, a wrapper page with the dashboard and fault code screens and its files
#include "apps/nbt-dash/page/dash.hpp"
#include "apps/nbt-dash/ram_files.h"
#include "platform/wrapper-page/wrapper-page.hpp"

// the platform's startup guard and proofs live in the install folder; the kill files are this app's own,
// nbt-aacp's and BimmerConnect Lite's, on either USB port. The platform's DME record ("did") is never used: readings()
// is 0. The reader's stdout and stderr go to their own file: the reader's log rotates on its own (core/logfile.hpp)
const wrapper_page::Files wrapper_page::files = {
    {NBTDASH_HOME, NBTDASH_HOME "/armed", NBTDASH_HOME "/attempt", NBTDASH_HOME "/attempt.tmp", NBTDASH_HOME "/disabled",
     NBTDASH_HOME "/disabled.tmp", RAM3_NBTDASH_LOADED, "/fs/usb0/disable_nbtdash.txt", "/fs/usb1/disable_nbtdash.txt",
     "/fs/usb0/disable_aacp.txt", "/fs/usb1/disable_aacp.txt", "/fs/usb0/disable_bimmerconnectlite.txt",
     "/fs/usb1/disable_bimmerconnectlite.txt"},
    NBTDASH_HOME "/proven", NBTDASH_HOME "/proven.tmp", NBTDASH_HOME "/active", NBTDASH_HOME "/active.tmp",
    NBTDASH_HOME "/displayed", NBTDASH_HOME "/displayed.tmp", NBTDASH_HOME "/libNbtDash.so",
    NBTDASH_HOME "/nbt_dash_reader", RAM3_NBTDASH_READER_OUT, RAM3_NBTDASH_WANT, RAM3_NBTDASH_WANT ".tmp",
    "/fs/ram3/nbtdash-unused", RAM3_NBTDASH_PAGE_LOG, "NBT_DASH"
};

extern "C" {
__attribute__((visibility("default"))) wrapper_page::Descriptor pluginAppInfo =
    {1, 1, "NbtDash", "NBT-Project", wrapper_page::create<wrapper_page::Dash>, wrapper_page::destroy};
}
