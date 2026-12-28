// SPDX-License-Identifier: GPL-3.0-only
// What the reader needs from the diagnostic tunnel, so the same loop runs on the head unit (MOST, most_link.cpp) and
// on a PC (a pretend car, host_link.hpp). One request is in flight at a time; the loop never waits on the link.
#ifndef APPS_NBT_DASH_READER_LINK_HPP
#define APPS_NBT_DASH_READER_LINK_HPP

#include "core/tunnel.hpp"

namespace dash {

class Link {
public:
    virtual ~Link() {}
    // register on the tunnel; the answer may come later (ready()). False: it cannot start at all
    virtual bool start() = 0;
    // registered, the tunnel's address known and the link up: requests may go out
    virtual bool ready() = 0;
    // the MOST server answered the registration (false: the server version may not fit this head unit)
    virtual bool registered() = 0;
    // hand one wrapped request to the sender; false when it cannot be sent now (the reader then gives up)
    virtual bool send(const Bytes& frame) = 0;
    // the outcome of the last send: 0 still sending, 1 sent, -1 failed
    virtual int sent() = 0;
    // the next answer addressed to this reader, if any
    virtual bool take(Bytes& frame) = 0;
    // why the link is unusable for the rest of this run, or null
    virtual const char* failure() = 0;
    // one short line of counters for the log
    virtual void counters(char* line, unsigned size) = 0;
};

}

#endif
