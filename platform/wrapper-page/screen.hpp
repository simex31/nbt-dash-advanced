// SPDX-License-Identifier: GPL-3.0-only
// what one app shows on a wrapper page; the page calls it under its lock
#ifndef PLATFORM_WRAPPER_PAGE_SCREEN_HPP
#define PLATFORM_WRAPPER_PAGE_SCREEN_HPP
#include "platform/wrapper-reader/wrapper-reader.h"
#include "platform/idrive/idrive_framework.hpp"
#include <stdint.h>

namespace wrapper_page {
enum { max_images = 60, max_feeds = 8, max_buttons = 3 };

struct Feed {
    const char* property;
    unsigned interval_ms, quiet_ms;
    bool log_text;
};

class Screen {
public:
    // the image models from first() on, at most max_images of them
    virtual unsigned first() const = 0;
    virtual unsigned count() const = 0;
    virtual void select(const WrapperData&, unsigned* ids) = 0;
    // the images of an empty page, which the description installs
    virtual void blank(unsigned* ids) = 0;
    virtual unsigned readings() const { return WRAPPER_ALL; }
    virtual const Feed* feed(unsigned) const { return 0; }
    virtual void deliver(unsigned, const char*, uint64_t) {}
    virtual void enter() {}
    // the toolbar button was pressed; the page calls it under its lock (added by F10 iDrive Dashboard, 2026-12)
    virtual void press() {}
    // a page with several toolbar buttons: how many (actions 21, 22, ... in the app's template.xml), and which one was
    // pressed, from 0 (added by NBT Dash, 2026-12)
    virtual unsigned buttons() const { return 1; }
    virtual void pressed(unsigned) { press(); }
    // a short program in the app's folder that the page starts once per visit, after the first panel
    virtual const char* program() const { return 0; }
    virtual void speed(uint64_t, int, bool) {}
    virtual void expire(uint64_t) {}
    // a screen that times a run asks CDS for a steady speed more often
    virtual bool timing() const { return false; }
    // the page, for a screen with iDrive states of its own: called once from the page's constructor, and detach() from
    // its close() before it stops (added by NBT Dash, 2026-12)
    virtual void attach(bmw::PluginApp&) {}
    virtual void detach() {}

protected:
    ~Screen() {}
};

// copies the ids of a selected image set for the page
template<class Set> void copy(const Set& set, unsigned* ids) {
    for (unsigned i = 0; i < sizeof set.ids / sizeof set.ids[0]; ++i) ids[i] = set.ids[i];
}
}
#endif
