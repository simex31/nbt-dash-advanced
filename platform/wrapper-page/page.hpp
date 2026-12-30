// SPDX-License-Identifier: GPL-3.0-only
// HMI owns the page and the sidebar throughout the display session
#ifndef PLATFORM_WRAPPER_PAGE_PAGE_HPP
#define PLATFORM_WRAPPER_PAGE_PAGE_HPP
#include "platform/wrapper-page/poll.hpp"
#include "platform/wrapper-page/session.hpp"
#include "platform/wrapper-page/screen.hpp"
#include "platform/idrive/idrive_framework.hpp"
#include "platform/idrive/wakeup.hpp"
#include "platform/idrive/notice.hpp"

namespace wrapper_page {
class Page : public bmw::PluginApp {
public:
    Page(bmw::IDispatcher&, const char*, const bmw::Bundle&, const bmw::Bundle&, Screen&);
    void schedule();
    void close();
    void abandon();   // close() for a page that never started

private:
    class Task : public bmw::Runnable {
    public:
        typedef void (Page::*Work)();
        Task(Page& page, Work work) : page_(page), work_(work) {}
        void run() { (page_.*work_)(); }
    private:
        Page& page_;
        Work work_;
    };
    enum { builtins = 4, capacity = builtins + max_feeds };
    struct Subscription {
        Page* page;
        unsigned index;
        Feed feed;
        Poll poll;
        uint64_t received_ms;
        bool logged, silent;
    };
    struct Button {
        Page* page;
        unsigned index;
    };
    static bool focus(void*, const bmw::Parcel&);
    static bool refresh(void*, const bmw::Parcel&);
    static bool receive(void*, const bmw::BasicString<unsigned short>&);
    void configure();
    void reportSilence();
    void subscribe();
    void requestCurrent();
    static void wake(void*, unsigned);
    static void proofDue(void*, unsigned);
    void leave();
    void finishDrawing();
    void startVisit(uint64_t);
    void endTrial(bool proven);
    bool apply(const unsigned*, bool clearing = false);
    bool blank();
    void expireGet(unsigned, uint64_t);
    void reportPause(uint64_t);
    void prove();
    void proveFirst() { proveSlot(1); }
    void proveSpare() { proveSlot(2); }
    void proveSlot(unsigned);
    void tick() { dispatch(1); }
    void rescue() { dispatch(2); }
    void dispatch(unsigned);
    void fail(const char*);
    bool update(uint64_t);
    void writePermission();
    void requestReader(uint64_t, unsigned);
    Task proof_, proofSpare_, tick_, rescue_;
    page_runtime::Wakeup wakeup_, proofClock_;
    page_runtime::Notice notice_;
    const Install install_;
    // flash_lock_ is held over writes to flash, which may take seconds, and is taken before lock_; no callback of
    // the HMI takes it
    pthread_mutex_t lock_, cds_lock_, flash_lock_;
    Button buttons_[max_buttons];
    Subscription routes_[capacity];
    unsigned routeCount_;
    Permission permission_;
    Sample samples_[5];
    bool focused_, shown_, pending_, closing_, started_, failed_, hasImage_, subscribed_, proofDone_, drawn_, trial_;
    bool imagePending_, visitPending_;
    Screen& screen_;
    const bool timing_;
    const unsigned readings_;
    unsigned images_[max_images];
    unsigned seen_, timer_, queued_, live_, blankTries_, guardTries_;
    unsigned faults_, readerStarts_, refused_, proofTries_, proofAsks_, proofQueued_, leaves_;
    uint64_t created_, entered_, firstQuery_, firstShown_, readerAsked_, ticked_, left_ms_;
    pid_t reader_;
};
}
#endif
