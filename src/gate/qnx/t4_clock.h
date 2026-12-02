#ifndef T4_CLOCK_H
#define T4_CLOCK_H

#include "bg_msgs.h"

enum { T4_MSG_ADVANCE_CLOCK = 0x4254 };

typedef struct {
    bg_header_t header;
    uint64_t now_ns;
} t4_clock_t;

#endif
