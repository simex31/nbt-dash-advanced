// SPDX-License-Identifier: GPL-3.0-only
// nbt-hud: the iDrive plugin, a wrapper page with the HUD rpm switch, and the start of its service nbt_hud.
//
// The plugin loads at iDrive's start (autoStart in NbtHud.manifest). The platform's startup guard decides first, as
// for NBT Dash (platform/idrive/startup_guard.hpp): not armed, "disabled", a USB kill file, a same-boot reload or an
// unproven earlier start, and nothing loads, so nothing is started either. Once the page exists, the service is
// started once per boot (a RAM mark), in a process group of its own, as the platform starts its programs
// (platform/wrapper-page/launch.hpp), with its output in RAM. It is a separate process: when it fails, iDrive goes on.
#include "apps/nbt-hud/page/hud_screen.hpp"
#include "apps/nbt-hud/ram_files.h"
#include "platform/wrapper-page/launch.hpp"
#include "platform/wrapper-page/wrapper-page.hpp"
#include <fcntl.h>
#include <unistd.h>

const wrapper_page::Files wrapper_page::files = {
    {NBTHUD_HOME, NBTHUD_HOME "/armed", NBTHUD_HOME "/attempt", NBTHUD_HOME "/attempt.tmp", NBTHUD_HOME "/disabled",
     NBTHUD_HOME "/disabled.tmp", RAM3_NBTHUD_LOADED, "/fs/usb0/disable_nbthud.txt", "/fs/usb1/disable_nbthud.txt",
     "/fs/usb0/disable_aacp.txt", "/fs/usb1/disable_aacp.txt", "/fs/usb0/disable_bimmerconnectlite.txt",
     "/fs/usb1/disable_bimmerconnectlite.txt"},
    NBTHUD_HOME "/proven", NBTHUD_HOME "/proven.tmp", NBTHUD_HOME "/active", NBTHUD_HOME "/active.tmp",
    NBTHUD_HOME "/displayed", NBTHUD_HOME "/displayed.tmp", NBTHUD_HOME "/libNbtHud.so",
    NBTHUD_HOME "/nbt_hud", RAM3_NBTHUD_OUT, "/fs/ram3/nbthud-unused", "/fs/ram3/nbthud-unused.tmp",
    "/fs/ram3/nbthud-unused", RAM3_NBTHUD_PAGE_LOG, "NBT_HUD"
};

namespace {
void startService() {
    const int mark = open(RAM3_NBTHUD_LAUNCHED, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (mark < 0) { wrapper_page::note("service: already started in this boot"); return; }
    close(mark);
    const pid_t pid = wrapper_page::launch(wrapper_page::files.reader, "--service");
    wrapper_page::note(pid > 0 ? "service: started" : "service: start failed");
}

// D, S or M (HUD settings > Config): a process of its own beside the service, which ends by itself when it is unticked. A second
// one finds the first one's lock and leaves
void startLever() {
    const pid_t pid = wrapper_page::launch(wrapper_page::files.reader, "--lever");
    wrapper_page::note(pid > 0 ? "gearbox reader: started" : "gearbox reader: start failed");
}

bmw::PluginApp* create(bmw::IDispatcher& dispatcher, const char* name, const bmw::Bundle& params,
                       const bmw::Bundle& cfg) {
    bmw::PluginApp* app = wrapper_page::create<wrapper_page::HudScreen>(dispatcher, name, params, cfg);
    if (!app) return app;
    startService();
    wrapper_page::HudScreen::leverStart() = startLever;
    if (access(NBTHUD_LEVER, F_OK) == 0) startLever();
    return app;
}
}

extern "C" {
__attribute__((visibility("default"))) wrapper_page::Descriptor pluginAppInfo =
    {1, 1, "NbtHud", "NBT-Project", create, wrapper_page::destroy};
}
