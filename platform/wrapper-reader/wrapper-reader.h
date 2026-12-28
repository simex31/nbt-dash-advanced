// SPDX-License-Identifier: GPL-3.0-only
// display units and the record format shared by a wrapper page and its DME reader
#ifndef PLATFORM_WRAPPER_READER_WRAPPER_READER_H
#define PLATFORM_WRAPPER_READER_WRAPPER_READER_H

#define WRAPPER_DID_VERSION "S2 "

typedef struct {
    int rpm, kmh, nm, coolant, oil;
    unsigned valid;
} WrapperData;

enum WrapperValid {
    WRAPPER_RPM = 1u, WRAPPER_KMH = 2u, WRAPPER_NM = 4u, WRAPPER_COOLANT = 8u,
    WRAPPER_OIL = 16u, WRAPPER_ALL = 31u
};

#ifdef __cplusplus
#include "platform/picture/picture.hpp"

namespace wrapper {
// the RAM files of one app's reader, defined by that app; every app names the same lock
struct Files {
    const char *lock, *want, *did, *did_new;
};
extern const Files files;
}
#endif
#endif
