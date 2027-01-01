// SPDX-License-Identifier: GPL-3.0-only
// nbt-hud's draw guard: drawing into the HUD proves itself once per install, as the plugin's start does.
//
// The plugin's startup guard (platform/idrive/startup_guard.hpp) proves the page's start, in the first 2 minutes after
// an install. The HUD rpm is switched on later (the page's checkbox, or the installer's hud-on) and stays on across
// restarts, so a drawing that took the head unit down would come back at every start without that guard noticing:
// the plugin is proven by then. So drawing has a guard of its own, built like nbt-aacp's slots (src/idrive/aa_loader.c):
//   - before the first command into the HUD in a run, "draw-attempt" is written to flash (and flushed), unless the
//     install's drawing is proven already. No mark, no drawing.
//   - after 2 minutes of drawing in one run, "draw-proven" is written and "draw-attempt" goes. From then on short drives
//     do not count (nbt-aacp, 2026-12-11: a start cut short by the car going back to sleep is no crash).
//   - at the service's start, a "draw-attempt" left without "draw-proven" means the last drawing did not reach 2
//     minutes: the head unit went down, or the car was switched off, while it drew. The HUD rpm is then switched off
//     (the "draw" file removed) and the attempt cleared, so switching it on again gives it one more try.
// The installer removes both marks when it installs, so a new build proves its drawing again. So does another cluster.
#ifndef APPS_NBT_HUD_DRAW_GUARD_HPP
#define APPS_NBT_HUD_DRAW_GUARD_HPP

#include "platform/idrive/startup_guard.hpp"
#include <stdio.h>
#include <unistd.h>

namespace hud {

struct DrawPaths {
    const char *directory, *draw, *attempt, *attempt_tmp, *proven, *proven_tmp;
};

class DrawGuard {
public:
    enum { kProofMs = 120000, kProofTries = 3 };
    enum Start { kFresh, kProven, kTripped, kCleared };

    explicit DrawGuard(const DrawPaths& p)
        : p_(p), proven_(false), armed_(false), tries_(0), drawnMs_(0), lastMs_(-1) {}

    // once, at the service's start, before the draw file is read
    Start start() {
        proven_ = access(p_.proven, F_OK) == 0;   // only a proof that can be read counts
        // any doubt about an attempt counts as one
        const bool attempt = !page_guard::absent(p_.attempt);
        unlink(p_.attempt_tmp);
        unlink(p_.proven_tmp);
        if (proven_) {
            if (attempt) clearAttempt();
            return kProven;
        }
        if (!attempt) return kFresh;
        const bool on = !page_guard::absent(p_.draw);
        if (on) unlink(p_.draw);
        clearAttempt();
        return on ? kTripped : kCleared;
    }

    // just before the first command into the HUD in this run: false keeps the HUD empty
    bool open() {
        if (proven_ || armed_) return true;
        armed_ = page_guard::mark(p_.directory, p_.attempt, p_.attempt_tmp);
        if (!armed_) clearAttempt();   // the last flush can fail with the file there: nothing was drawn
        return armed_;
    }

    // every step: counts the time spent drawing; true once, when the drawing was proven in this run
    bool tick(bool drawing, long long now) {
        if (drawing && lastMs_ >= 0 && now > lastMs_) drawnMs_ += now - lastMs_;
        lastMs_ = drawing ? now : -1;
        if (proven_ || !armed_ || drawnMs_ < kProofMs || tries_ >= kProofTries) return false;
        ++tries_;
        if (!page_guard::mark(p_.directory, p_.proven, p_.proven_tmp)) return false;
        proven_ = true;
        clearAttempt();
        return true;
    }

    // another cluster than the one this was proven on (cluster_store.hpp): it has to prove itself again. False: a mark stayed
    bool reset() {
        unlink(p_.attempt);
        unlink(p_.proven);
        page_guard::sync_directory(p_.directory);
        proven_ = armed_ = false;
        tries_ = 0; drawnMs_ = 0; lastMs_ = -1;
        return page_guard::absent(p_.attempt) && page_guard::absent(p_.proven);
    }

    bool proven() const { return proven_; }
    bool armed() const { return armed_; }
    long long drawnMs() const { return drawnMs_; }

private:
    void clearAttempt() {
        unlink(p_.attempt);
        page_guard::sync_directory(p_.directory);
    }

    DrawPaths p_;
    bool proven_, armed_;
    int tries_;
    long long drawnMs_, lastMs_;
};

}

#endif
