// SPDX-License-Identifier: GPL-3.0-only
// see most_link.hpp
#include "apps/nbt-dash/reader/most_link.hpp"
#include <stdio.h>
#include <string.h>

namespace dash {
namespace most = nbt::most;

MostLink::MostLink(const char* name)
    : name_(name), started_(false), up_(false), pending_(false), outcome_(1), target_(0), device_(0), head_(0), count_(0),
      received_(0), others_(0), dropped_(0), oversize_(0), failure_(0) {
    pthread_mutex_init(&lock_, NULL);
    pthread_cond_init(&wake_, NULL);
}

bool MostLink::start() {
    if (started_) return true;
    started_ = true;
    pthread_t sender;
    // the same registration as the F10 reader: our key for 06/F0, a link listener, and one route for the tunnel's
    // function with any operation (results for other clients are dropped in receive())
    if (!most_.setInfoTap(&registry, this) || !most_.addDevCtrl(kTunnelKey) || !most_.addLinkListener(&link, this) ||
        !most_.addRoute(kTunnelBlock, kTunnelInst, kTunnelFkt, most::kAny, &receive, this))
        return false;
    if (pthread_create(&sender, NULL, &worker, this) != 0) return false;
    pthread_detach(sender);
    return true;
}

void MostLink::registry(uint32_t id, const uint8_t* bytes, uint32_t size, void* self) {
    if (id != most::kAttrRegistry) return;
    MostLink& t = *static_cast<MostLink*>(self);
    Lock guard(t.lock_);
    unsigned address = 0;
    const RegistryResult r = tunnelAddress(bytes, size, address);
    if (r == kRegistryBad) return;                                   // a broken attribute changes nothing
    if (r == kRegistryAmbiguous) { t.fail("registry-ambiguous"); return; }
    if (r == kRegistryNoTunnel) { if (t.target_) t.fail("registry-tunnel-gone"); return; }
    if (t.target_ && address != t.target_) { t.fail("registry-change"); return; }   // iDrive restarted under us
    t.target_ = address;
}

void MostLink::link(most::LinkState state, void* self) {
    MostLink& t = *static_cast<MostLink*>(self);
    Lock guard(t.lock_);
    if (state == most::kRegistering && !t.up_) return;
    if (state != most::kUp || t.up_) { t.fail("link-state"); return; }
    t.device_ = t.most_.deviceId();
    if (!t.device_) { t.fail("device"); return; }
    t.up_ = true;
}

void MostLink::receive(const most::View& frame, void* self) {
    MostLink& t = *static_cast<MostLink*>(self);
    Lock guard(t.lock_);
    ++t.received_;
    Envelope e = {frame.src, frame.dst, frame.fblock, frame.inst, frame.fkt, frame.op};
    if (!ours(e, t.target_, t.device_)) { ++t.others_; return; }    // another client's answer, or not a result
    if (!frame.data || frame.len > unsigned(kFrameMax)) { ++t.oversize_; return; }
    if (t.count_ == unsigned(kSlots)) { ++t.dropped_; return; }    // the loop is behind: drop, never grow
    Slot& s = t.ring_[(t.head_ + t.count_) % kSlots];
    s.size = unsigned(frame.len);
    memcpy(s.data, frame.data, frame.len);
    ++t.count_;
}

void* MostLink::worker(void* self) {
    MostLink& t = *static_cast<MostLink*>(self);
    if (!t.most_.start(t.name_)) {
        Lock guard(t.lock_);
        t.fail("registration");
        return NULL;
    }
    for (;;) {
        most::Msg msg;
        {
            Lock guard(t.lock_);
            while (!t.failure_ && !t.pending_) pthread_cond_wait(&t.wake_, &t.lock_);
            if (t.failure_) return NULL;
            // opType 0 is Start on a method such as the tunnel's 050 (not a property Set): the same request as the F10
        // dashboard's transport, which read DDE, EGS and RDC this way on a car. Do not change it to another op
        msg.src = 0; msg.dst = uint16_t(t.target_); msg.inst = kTunnelInst; msg.fblock = kTunnelBlock;
            msg.fkt = kTunnelFkt; msg.txType = 0; msg.opType = 0; msg.varTag = 1; msg.varVal = 0; msg.hdrTag = 0xFFFF;
            msg.data = t.outgoing_;
        }
        // the DSI send can block even after the answer came (F10): outside the lock
        const bool ok = t.most_.send(msg);
        Lock guard(t.lock_);
        t.pending_ = false;
        t.outcome_ = ok ? 1 : -1;
    }
}

bool MostLink::ready() {
    Lock guard(lock_);
    return !failure_ && up_ && target_ && most_.state() == most::kUp && most_.deviceId() == device_;
}

bool MostLink::send(const Bytes& frame) {
    Lock guard(lock_);
    if (failure_ || pending_ || frame.empty() || !up_ || !target_) return false;
    outgoing_ = frame;
    pending_ = true;
    outcome_ = 0;
    pthread_cond_signal(&wake_);
    return true;
}

bool MostLink::registered() {
    Lock guard(lock_);
    return up_;
}

int MostLink::sent() {
    Lock guard(lock_);
    return outcome_;
}

bool MostLink::take(Bytes& frame) {
    Lock guard(lock_);
    if (!count_) return false;
    const Slot& s = ring_[head_];
    frame.assign(s.data, s.data + s.size);
    head_ = (head_ + 1) % kSlots;
    --count_;
    return true;
}

const char* MostLink::failure() {
    Lock guard(lock_);
    if (!failure_ && up_ && (most_.state() != most::kUp || most_.deviceId() != device_)) fail("link-lost");
    return failure_;
}

void MostLink::counters(char* line, unsigned size) {
    Lock guard(lock_);
    const nbt::most::ClientStats stats = most_.stats();
    snprintf(line, size, "MOST %u in, %u for others, %u dropped, %u too long, %u sends with a nonzero DSI result",
             received_, others_, dropped_, oversize_, unsigned(stats.sendRcNonZero));
}

}
