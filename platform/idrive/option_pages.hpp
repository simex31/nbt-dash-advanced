// SPDX-License-Identifier: GPL-3.0-only
// The pages behind iDrive's OPTION button (tools/build/option_pages.py writes them into the description): a state that
// comes into view or a button that is pressed becomes a job, and the job runs on the page's own dispatcher.
//
// Threads, as apps/nbt-dash/page/fault_screen.hpp and platform/idrive/notice.hpp: iDrive's handlers only count the
// job and arm a Wakeup; its thread posts one task to the dispatcher, which runs every job due, in order, and only
// there are iDrive's models updated. Nothing here holds a lock across an iDrive call (myNBT f8e055ba). A press that
// comes twice before the dispatcher runs is run twice (a checkbox pressed twice is back where it was).
//
// No heap, no constructor at load time: an OptionPages is a member of the app's screen, built in the page's create().
#ifndef PLATFORM_IDRIVE_OPTION_PAGES_HPP
#define PLATFORM_IDRIVE_OPTION_PAGES_HPP

#include "platform/idrive/idrive_framework.hpp"
#include "platform/idrive/wakeup.hpp"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

namespace page_runtime {

// the first line of a small file, without its line break; false when there is none
inline bool first_line(const char* path, char* out, unsigned size) {
    if (!size) return false;
    out[0] = 0;
    const int fd = open(path, O_RDONLY);
    if (fd < 0) return false;
    ssize_t n;
    do n = read(fd, out, size - 1); while (n < 0 && errno == EINTR);
    close(fd);
    if (n <= 0) { out[0] = 0; return false; }
    out[n] = 0;
    for (char* c = out; *c; ++c) if (*c == '\n' || *c == '\r') { *c = 0; break; }
    for (char* c = out; *c; ++c) if ((unsigned char)*c < 32 || (unsigned char)*c > 126) *c = '?';
    return out[0] != 0;
}

// the end of a log: whole lines from the last size - 1 bytes
inline unsigned tail(const char* path, char* out, unsigned size) {
    if (!size) return 0;
    out[0] = 0;
    if (size < 2) return 0;
    const int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    const off_t end = lseek(fd, 0, SEEK_END);
    const off_t from = end > off_t(size - 1) ? end - off_t(size - 1) : 0;
    ssize_t n = -1;
    if (end >= 0 && lseek(fd, from, SEEK_SET) == from)
        do n = read(fd, out, size - 1); while (n < 0 && errno == EINTR);
    close(fd);
    if (n <= 0) { out[0] = 0; return 0; }
    out[n] = 0;
    char* start = out;
    if (from > 0) {                      // the first line is cut: it goes
        char* nl = strchr(out, '\n');
        start = nl ? nl + 1 : out + n;
    }
    const unsigned left = unsigned(strlen(start));
    memmove(out, start, left + 1);
    for (char* c = out; *c; ++c) if (*c != '\n' && ((unsigned char)*c < 32 || (unsigned char)*c > 126)) *c = '?';
    return left;
}

// the About pages' lines that both apps share (the author asked for his nick and his GitHub profile)
static const char* const kAuthor = "Built by simex31, github.com/simex31";
static const char* const kLicence = "GPL-3.0; the MOST client PolyForm Noncommercial: noncommercial use only";

// "Version 0.1.12, build 1a2b3c4d 2026-12-27": the installer's version file and the build's id, either may be missing
inline void version_line(const char* version_file, const char* build_file, char* out, unsigned size) {
    char version[40], build[64];
    const bool v = first_line(version_file, version, sizeof version);
    const bool b = first_line(build_file, build, sizeof build);
    snprintf(out, size, "Version %s%s%s", v ? version : "unknown", b ? ", build " : "", b ? build : "");
}

class OptionPages {
public:
    enum { kMaxJobs = 32, kMaxQueued = kMaxJobs * 8 };   // room for every job's 8: none is dropped
    typedef void (*Run)(void* owner, unsigned job);

    OptionPages(Run run, void* owner)
        : run_(run), owner_(owner), page_(0), clock_(wake, this), task_(*this), queued_(0), count_(0),
          posted_(false), closing_(false) {
        pthread_mutex_init(&lock_, 0);
        for (unsigned i = 0; i < unsigned(kMaxJobs); ++i) { slots_[i].pages = this; slots_[i].job = i; due_[i] = 0; }
    }

    // from the page's constructor, before iDrive delivers anything
    void attach(bmw::PluginApp& page) { page_ = &page; }
    bool attached() const { return page_ != 0; }
    bmw::PluginApp* page() const { return page_; }

    // the job runs each time the state comes into view
    bool onShown(unsigned state, unsigned job) {
        if (!page_ || job >= unsigned(kMaxJobs)) return false;
        const bmw::FocusHandler handler = {&slots_[job], shown};
        page_->addHandler(state, 1, handler);
        return true;
    }

    // the job runs each time the action (a button, a checkbox) is pressed
    bool onAction(unsigned action, unsigned job) {
        if (!page_ || job >= unsigned(kMaxJobs)) return false;
        const bmw::FocusHandler handler = {&slots_[job], pressed};
        page_->addHandler(action, handler);
        return true;
    }

    // a job of the app's own, as if a state had come into view
    void ask(unsigned job) { due(job); }

    void close() {
        pthread_mutex_lock(&lock_);
        closing_ = true;
        pthread_mutex_unlock(&lock_);
        clock_.close();
    }

    // how work reaches the page's dispatcher: PluginApp::post; the PC tests put their own queue here
    typedef void (*Post)(bmw::PluginApp& page, bmw::Runnable* task);
    static Post& poster() {
        static Post post = &postToPage;
        return post;
    }

    unsigned ran() const { return count_; }

private:
    struct Slot {
        OptionPages* pages;
        unsigned job;
    };
    class Task : public bmw::Runnable {
    public:
        explicit Task(OptionPages& pages) : pages_(pages) {}
        void run() { pages_.work(); }
    private:
        OptionPages& pages_;
    };

    Run run_;
    void* owner_;
    bmw::PluginApp* page_;
    Wakeup clock_;
    Task task_;
    pthread_mutex_t lock_;
    Slot slots_[kMaxJobs];
    unsigned due_[kMaxJobs];            // how often each job is in the queue
    unsigned char queue_[kMaxQueued];   // the jobs due, in the order they were asked for
    unsigned queued_;
    unsigned count_;
    bool posted_, closing_;

    static void postToPage(bmw::PluginApp& page, bmw::Runnable* task) { page.post(task, 0); }

    static bool shown(void* context, const bmw::Parcel& parcel) {
        bool active = false;
        if (!parcel.readBool(active)) return false;
        const Slot& s = *static_cast<Slot*>(context);
        if (active) s.pages->due(s.job);
        return true;
    }

    static bool pressed(void* context, const bmw::Parcel&) {
        const Slot& s = *static_cast<Slot*>(context);
        s.pages->due(s.job);
        return true;
    }

    void due(unsigned job) {
        if (job >= unsigned(kMaxJobs)) return;
        pthread_mutex_lock(&lock_);
        const bool ok = !closing_ && page_;
        if (ok && due_[job] < 8 && queued_ < unsigned(kMaxQueued)) {   // a held button does not pile up work
            ++due_[job];
            queue_[queued_++] = (unsigned char)job;
        }
        pthread_mutex_unlock(&lock_);
        if (ok) clock_.arm(0, 0);
    }

    // on the Wakeup's thread: one task at a time on the dispatcher
    static void wake(void* context, unsigned) {
        OptionPages& p = *static_cast<OptionPages*>(context);
        pthread_mutex_lock(&p.lock_);
        const bool post = p.queued_ && !p.closing_ && !p.posted_;
        if (post) p.posted_ = true;
        pthread_mutex_unlock(&p.lock_);
        if (post) poster()(*p.page_, &p.task_);
    }

    // on the dispatcher
    void work() {
        unsigned char jobs[kMaxQueued];
        pthread_mutex_lock(&lock_);
        const unsigned n = closing_ ? 0 : queued_;
        memcpy(jobs, queue_, n);
        queued_ = 0;
        for (unsigned i = 0; i < unsigned(kMaxJobs); ++i) due_[i] = 0;
        posted_ = false;
        pthread_mutex_unlock(&lock_);
        for (unsigned i = 0; i < n; ++i) { ++count_; run_(owner_, jobs[i]); }
    }
};

}

#endif
