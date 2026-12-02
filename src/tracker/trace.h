#ifndef TRACKER_TRACE_H
#define TRACKER_TRACE_H

#include "bg_trace.h"
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    bg_trace_header_t header;
    size_t count;
    double *values;
} tracker_trace_t;

int tracker_trace_read(FILE *input, tracker_trace_t *trace);
void tracker_trace_free(tracker_trace_t *trace);
/* UINT64_MAX marks an offset outside the supported range. */
uint64_t tracker_offset_ns(size_t index, double rate_hz);

#endif
