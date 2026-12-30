// SPDX-License-Identifier: GPL-3.0-only
// asks the driver to leave the head unit on while a newly installed app proves its first start
#ifndef PLATFORM_IDRIVE_NOTICE_HPP
#define PLATFORM_IDRIVE_NOTICE_HPP
#include "platform/idrive/idrive_framework.hpp"
#include "platform/idrive/new_apps.hpp"
#include "platform/idrive/page_runtime.hpp"
#include "platform/idrive/wakeup.hpp"

#ifndef NOTICE_CHECK_MS
#define NOTICE_CHECK_MS 125000
#define NOTICE_OPEN_MS 5000
#define NOTICE_DONE_MS 10000
#endif

namespace page_runtime {
class Notice : public bmw::Runnable {
public:
    // ids in tools/build/first_start_notice.py
    enum { line_model = 6, title_model = 9, state = 11, event = 12, dismiss = 13, button_model = 14 };

    typedef void (*Log)(const char*);

    Notice(bmw::PluginApp& page, Log log)
        : page_(page), log_(log), spare_(*this), clock_(wake, this),
          started_(0), closes_(0), queued_(0), opened_(false), shown_(false), closing_(false) {
        pthread_mutex_init(&lock_, 0);
        bmw::FocusHandler focus = {this, onFocus}, button = {this, onDismiss};
        page.addHandler(state, 1, focus);
        page.addHandler(dismiss, button);
    }

    // several apps can be new at once: the first to load speaks for all of them
    void start() {
        started_ = now_ms();
        if (!first_new_app(started_)) return;
        clock_.arm(NOTICE_OPEN_MS, 0);
    }

    void close() {
        pthread_mutex_lock(&lock_);
        closing_ = true;
        pthread_mutex_unlock(&lock_);
        clock_.close();
    }

    void run() { step(1); }

private:
    // a second task: one stamped before the clock was set back waits, and the other passes it
    class Spare : public bmw::Runnable {
    public:
        explicit Spare(Notice& notice) : notice_(notice) {}
        void run() { notice_.step(2); }
    private:
        Notice& notice_;
    };

    void step(unsigned slot) {
        pthread_mutex_lock(&lock_);
        queued_ &= ~slot;
        const bool closing = closing_, shown = shown_;
        const uint64_t closes = closes_;
        pthread_mutex_unlock(&lock_);
        if (closing) return;
        const uint64_t now = now_ms();
        // before write(), which changes the title when the first run is this late
        if (!opened_) {
            page_.updateModel(title_model, "Please wait");
            page_.updateModel(button_model, "OK");
        }
        if (!opened_ || shown) write(now, shown);
        if (!opened_) {
            opened_ = true;
            log_("notice: asked for");
            page_.triggerEvent(event);
        } else if (shown && closes && now >= closes) hide();
    }

    // the check lasts until the app that started last had its two minutes
    uint64_t end() const { return last_new_app(started_) + NOTICE_CHECK_MS; }

    static void wake(void* context, unsigned) {
        Notice& notice = *static_cast<Notice*>(context);
        const bool over = now_ms() >= notice.end();
        pthread_mutex_lock(&notice.lock_);
        // neither task is posted again while it is still queued
        const unsigned slot = notice.closing_ || notice.queued_ == 3 ? 0 : (notice.queued_ & 1) ? 2 : 1;
        notice.queued_ |= slot;
        const bool again = !notice.closing_ && (notice.shown_ || !over);
        pthread_mutex_unlock(&notice.lock_);
        if (slot) notice.page_.post(slot == 1 ? static_cast<bmw::Runnable*>(&notice) : &notice.spare_, 0);
        if (again) notice.clock_.arm(1000, 0);
    }

    static bool onFocus(void* context, const bmw::Parcel& parcel) {
        Notice& notice = *static_cast<Notice*>(context);
        bool shown = false;
        if (!parcel.readBool(shown)) return false;
        pthread_mutex_lock(&notice.lock_);
        notice.shown_ = shown && !notice.closing_;
        const bool wake = notice.shown_;
        pthread_mutex_unlock(&notice.lock_);
        // iDrive holds the popup back behind its welcome screen, so it can open late
        notice.log_(wake ? "notice: shown" : "notice: gone");
        if (wake) notice.clock_.arm(0, 0);
        return true;
    }

    static bool onDismiss(void* context, const bmw::Parcel&) {
        static_cast<Notice*>(context)->hide();
        return true;
    }

    void hide() {
        pthread_mutex_lock(&lock_);
        const bool shown = shown_ && !closing_;
        shown_ = false;
        pthread_mutex_unlock(&lock_);
        // iDrive does not check that the popup is still open
        if (shown) page_.triggerEvent(event, bmw::Parcel(false));
    }

    void write(uint64_t now, bool shown) {
        const uint64_t end = this->end();
        char first[80];
        if (now < end) {
            const unsigned left = unsigned((end - now + 999) / 1000);
            snprintf(first, sizeof first, "Checking new apps for stability (%u:%02u)...", left / 60, left % 60);
            line(0, first);
            line(1, "Please do not turn off or restart the system,");
            line(2, "lock the vehicle or turn off the engine.");
            return;
        }
        // the time to read it starts once it can be read
        if (!closes_ && shown) closes_ = now + NOTICE_DONE_MS;
        page_.updateModel(title_model, "Check finished");
        line(0, "Successfully checked.");
        line(1, "This message will not be shown again");
        line(2, "for the apps installed now.");
    }

    void line(unsigned index, const char* text) { page_.updateModel(line_model + index, text); }

    bmw::PluginApp& page_;
    Log log_;
    Spare spare_;
    Wakeup clock_;
    pthread_mutex_t lock_;
    uint64_t started_, closes_;
    unsigned queued_;
    bool opened_, shown_, closing_;
};
}
#endif
