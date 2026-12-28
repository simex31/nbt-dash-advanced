// SPDX-License-Identifier: GPL-3.0-only
// The fault list in iDrive's own text screens (panel/layout.py adds them to the description): a list state with one
// row per unit and per code, and a detail state for the row pressed. The rows come from fault_book.hpp.
//
// How it fits the wrapper page: the fault screen reads the codes as before. Once the scan is in, the
// fault code button opens this list; Back returns to the Engine screen. The list reads the fault record in RAM only, so it
// needs no reader and sends nothing to the car.
//
// Threads, as platform/idrive/notice.hpp does it: iDrive's handlers (focus, the pressed row) and the page's own calls
// only note what is due and arm a Wakeup; its thread posts the work to the page's dispatcher, which reads the record
// and calls iDrive. No iDrive call is made while the page lock is held (myNBT f8e055ba: a page that held its lock
// across iDrive calls froze on a split-screen change).
#ifndef APPS_NBT_DASH_PAGE_FAULT_SCREEN_HPP
#define APPS_NBT_DASH_PAGE_FAULT_SCREEN_HPP

#include "apps/nbt-dash/page/fault_book.hpp"
#include "platform/idrive/data_table.hpp"
#include "platform/idrive/page_runtime.hpp"
#include "platform/idrive/wakeup.hpp"
#include <pthread.h>

namespace dash_page {

// ids in panel/layout.py (fault_screens)
struct FaultIds {
    enum { list_state = 40, detail_state = 41, list_event = 9040, row_action = 451, heading_model = 62,
           list_model = 63, detail_model = 64 };
};

class FaultScreen {
public:
    explicit FaultScreen(const char* record)
        : record_path_(record), page_(0), clock_(wake, this), show_(*this, kShow), fill_(*this, kFill),
          detail_(*this, kDetail), due_(0), row_(-1), closing_(false), opened_(0) {
        pthread_mutex_init(&lock_, 0);
        record_[0] = 0;
    }

    // from the page's constructor: the handlers of the two states and of a pressed row
    void attach(bmw::PluginApp& page) {
        page_ = &page;
        bmw::FocusHandler list = {this, onList}, detail = {this, onDetail}, row = {this, onRow};
        page.addHandler(FaultIds::list_state, 1, list);
        page.addHandler(FaultIds::detail_state, 1, detail);
        page.addHandler(FaultIds::row_action, row);
    }

    bool attached() const { return page_ != 0; }

    // the fault code button on the fault screen; called under the page lock, so it only notes the wish
    void open() { due(kShow); }

    unsigned opened() const { return opened_; }

    // how work reaches the page's dispatcher: PluginApp::post; the PC tests put their own queue here
    typedef void (*Post)(bmw::PluginApp& page, bmw::Runnable* task);
    static Post& poster() {
        static Post post = &postToPage;
        return post;
    }

    void close() {
        pthread_mutex_lock(&lock_);
        closing_ = true;
        pthread_mutex_unlock(&lock_);
        clock_.close();
    }

private:
    enum Job { kShow = 1, kFill = 2, kDetail = 4 };
    static void postToPage(bmw::PluginApp& page, bmw::Runnable* task) { page.post(task, 0); }
    class Task : public bmw::Runnable {
    public:
        Task(FaultScreen& screen, Job job) : screen_(screen), job_(job) {}
        void run() { screen_.work(job_); }
    private:
        FaultScreen& screen_;
        Job job_;
    };

    const char* record_path_;
    bmw::PluginApp* page_;
    page_runtime::Wakeup clock_;
    Task show_, fill_, detail_;
    pthread_mutex_t lock_;
    unsigned due_;
    int row_;
    bool closing_;
    unsigned opened_;
    // the dispatcher's own: the record, the book and the text of one list row or the detail screen
    char record_[kRecordMax];
    FaultBook book_;
    char text_[kDetailText];

    void due(Job job) {
        pthread_mutex_lock(&lock_);
        const bool ok = !closing_ && page_;
        if (ok) due_ |= job;
        pthread_mutex_unlock(&lock_);
        if (ok) clock_.arm(0, 0);
    }

    static void wake(void* context, unsigned) {
        FaultScreen& s = *static_cast<FaultScreen*>(context);
        pthread_mutex_lock(&s.lock_);
        const unsigned jobs = s.closing_ ? 0 : s.due_;
        s.due_ = 0;
        pthread_mutex_unlock(&s.lock_);
        if (jobs & kShow) poster()(*s.page_, &s.show_);
        if (jobs & kFill) poster()(*s.page_, &s.fill_);
        if (jobs & kDetail) poster()(*s.page_, &s.detail_);
    }

    static bool onList(void* context, const bmw::Parcel& parcel) {
        bool shown = false;
        if (!parcel.readBool(shown)) return false;
        if (shown) static_cast<FaultScreen*>(context)->due(kFill);
        return true;
    }

    static bool onDetail(void* context, const bmw::Parcel& parcel) {
        bool shown = false;
        if (!parcel.readBool(shown)) return false;
        if (shown) static_cast<FaultScreen*>(context)->due(kDetail);
        return true;
    }

    // iDrive passes the row of the list that was pressed; the detail state opens next (one combined action). The
    // detail is filled from here, as myNBT 1.3 does, so it does not hang on which of the two iDrive reports first
    static bool onRow(void* context, const bmw::Parcel& parcel) {
        FaultScreen& s = *static_cast<FaultScreen*>(context);
        int row = -1;
        if (!parcel.readInt32(row)) row = -1;
        pthread_mutex_lock(&s.lock_);
        s.row_ = row;
        pthread_mutex_unlock(&s.lock_);
        s.due(kDetail);
        return true;
    }

    // on the dispatcher
    void work(Job job) {
        pthread_mutex_lock(&lock_);
        const bool closing = closing_;
        const int row = row_;
        pthread_mutex_unlock(&lock_);
        if (closing) return;
        if (job == kShow) {
            ++opened_;
            page_->triggerEvent(FaultIds::list_event);
            return;
        }
        const uint64_t now = page_runtime::now_ms();
        if (job == kFill) {
            if (!page_runtime::read_record(record_path_, record_, sizeof record_) || !book_.parse(record_)) book_.clear();
            book_.heading(now, text_, sizeof text_);
            page_->updateModel(FaultIds::heading_model, text_);
            bmw::DataTable<1> rows;
            for (unsigned r = 0; r < book_.rows(); ++r) {
                book_.rowText(r, text_, kRowText);
                rows.put(r, 0, text_);
            }
            page_->updateModel(FaultIds::list_model, rows);
            return;
        }
        book_.detail(row < 0 ? book_.rows() : unsigned(row), now, text_, sizeof text_);
        bmw::DataTable<1> lines;
        lines.put(0, 0, text_);
        page_->updateModel(FaultIds::detail_model, lines);
    }
};

}

#endif
