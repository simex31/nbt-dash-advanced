// SPDX-License-Identifier: GPL-3.0-only
// The diagnostic tunnel over MOST on the head unit: the F10 dashboard's reader transport (apps/car-f10/reader/
// transport.cpp at aa177ec, which read DDE, EGS and RDC through it on an F10) behind the Link the reader loop uses.
//
// Threads: the DSI callback thread (registry, link state, answers) and one sender thread made once in start(); the
// loop's thread only takes copies. Everything they share is under one mutex (__sync is a no-op on GCC 4.4.2).
// Answers go into a fixed ring of kSlots frames: a flood of messages for other clients costs nothing, and a full ring
// drops and counts instead of growing. The process ends with _exit(): DSI keeps its callbacks until then, so the
// threads are never joined (F10).
#ifndef APPS_NBT_DASH_READER_MOST_LINK_HPP
#define APPS_NBT_DASH_READER_MOST_LINK_HPP

#include "apps/nbt-dash/reader/link.hpp"
#include "core/route.hpp"
#include "platform/most-dsi/most/client.hpp"
#include <pthread.h>

namespace dash {

class MostLink : public Link {
public:
    enum { kSlots = 8, kFrameMax = 16 + kMaxUds };

    explicit MostLink(const char* name = "NBTDASH_DIAG");   // the client's name at the MOST server
    bool start();
    bool ready();
    bool registered();
    bool send(const Bytes& frame);
    int sent();
    bool take(Bytes& frame);
    const char* failure();
    void counters(char* line, unsigned size);

private:
    struct Slot { unsigned size; uint8_t data[kFrameMax]; };
    struct Lock {
        pthread_mutex_t& m;
        explicit Lock(pthread_mutex_t& mutex) : m(mutex) { pthread_mutex_lock(&m); }
        ~Lock() { pthread_mutex_unlock(&m); }
    };

    static void registry(uint32_t id, const uint8_t* bytes, uint32_t size, void* self);
    static void link(nbt::most::LinkState state, void* self);
    static void receive(const nbt::most::View& frame, void* self);
    static void* worker(void* self);
    void fail(const char* why) { if (!failure_) failure_ = why; pthread_cond_signal(&wake_); }

    nbt::most::Client most_;
    const char* name_;
    pthread_mutex_t lock_;
    pthread_cond_t wake_;
    bool started_, up_, pending_;
    int outcome_;                 // of the last send: 0 sending, 1 sent, -1 failed
    unsigned target_, device_;
    Bytes outgoing_;
    Slot ring_[kSlots];
    unsigned head_, count_;
    unsigned received_, others_, dropped_, oversize_;
    const char* failure_;

    MostLink(const MostLink&);
    MostLink& operator=(const MostLink&);
};

}

#endif
