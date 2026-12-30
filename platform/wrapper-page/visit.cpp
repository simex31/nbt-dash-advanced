// SPDX-License-Identifier: GPL-3.0-only
// keep accepted model selections across focus changes
#include "platform/wrapper-page/page.hpp"

namespace wrapper_page {
void Page::fail(const char* reason) {
    reportSilence();
    failed_ = true;
    shown_ = false;
    ++faults_;
    note(reason);
    clearRequests();
}

void Page::leave() {
    ++leaves_;
    left_ms_ = page_runtime::now_ms();
    clearRequests();
    if (!failed_) reportSilence();
    for (unsigned i = 0; i < routeCount_; ++i) routes_[i].poll.blur();
    visitPending_ = started_ = false;
}

void Page::finishDrawing() {
    if (!trial_ || imagePending_) return;
    endDrawing(install_, false);
    trial_ = false;
}

// finishDrawing() and the proof for the dispatcher: called with lock_ held, which is let go while the flash is written
void Page::endTrial(bool proven) {
    if (!trial_ || imagePending_) return;
    pthread_mutex_unlock(&lock_);
    pthread_mutex_lock(&flash_lock_);
    pthread_mutex_lock(&lock_);
    // close() may have ended it meanwhile, and a proof needs the panel still shown
    if (trial_ && (!proven || (started_ && shown_))) {
        pthread_mutex_unlock(&lock_);
        const bool kept = endDrawing(install_, proven);
        pthread_mutex_lock(&lock_);
        trial_ = false;
        if (proven) {
            drawn_ = kept;
            note(drawn_ ? "image updates stable" : "image stability proof not written");
        }
    }
    pthread_mutex_unlock(&flash_lock_);
}

void Page::startVisit(uint64_t now) {
    blankTries_ = 0;
    if (!shown_ && !hasImage_) return;
    // A reader that was asked for nothing this long has left; its process id may be another program's by now.
    const unsigned reader_gone_ms = 20000;
    if (left_ms_ && now >= left_ms_ + reader_gone_ms) reader_ = 0;
    const Owner who = drawn_ ? ours : owner(install_);
    bool marked = who != unknown;
    if (!drawn_ && who == ours) {
        // The mark is on the flash before anything is drawn. It is written without lock_.
        const unsigned left = leaves_;
        pthread_mutex_unlock(&lock_);
        pthread_mutex_lock(&flash_lock_);
        pthread_mutex_lock(&lock_);
        if (left == leaves_) {
            pthread_mutex_unlock(&lock_);
            marked = beginDrawing();
            pthread_mutex_lock(&lock_);
            if (marked) trial_ = true;
        }
        pthread_mutex_unlock(&flash_lock_);
        // the page was left meanwhile: nothing is drawn, and the end of this dispatch takes the mark away
        if (left != leaves_) return;
    }
    if (!marked) {
        if (++guardTries_ < 3) {
            visitPending_ = true;
        } else {
            // without the guard no model may change, so the last images stay until the next visit
            fail("display guard unavailable");
        }
        return;
    }
    started_ = true;
    screen_.enter();
    entered_ = now;
    memset(samples_, 0, sizeof samples_);
    for (unsigned i = 0; i < routeCount_; ++i) {
        routes_[i].poll.refresh();
        routes_[i].received_ms = 0;
    }
    clearRequests();
    firstQuery_ = firstShown_ = readerAsked_ = 0;
    seen_ = permission_.mask = readerStarts_ = refused_ = 0;
}

// focus can change while the dispatcher waits for a model call to return
bool Page::apply(const unsigned* target, bool clearing) {
    bool accepted = true;
    for (unsigned i = 0; i < screen_.count(); ++i) {
        if (images_[i] == target[i]) continue;
        imagePending_ = true;
        hasImage_ = true;
        pthread_mutex_unlock(&lock_);
        const bool ok = updateModel(screen_.first()+i, bmw::ImageID(target[i]));
        pthread_mutex_lock(&lock_);
        imagePending_ = false;
        images_[i] = ok ? target[i] : 0;
        if (!started_) {
            endTrial(false);
            return true;
        }
        if (!ok) {
            if (!clearing) return false;
            accepted = false;
        }
    }
    return accepted;
}

bool Page::blank() {
    if (blankTries_ < 5) ++blankTries_;
    unsigned empty[max_images];
    screen_.blank(empty);
    const bool ok = apply(empty, true);
    if (started_ && ok) hasImage_ = false;
    return ok;
}
}
