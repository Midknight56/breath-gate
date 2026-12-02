#ifndef BG_TRACE_H
#define BG_TRACE_H

#define BG_TRACE_PATIENT "# patient="
#define BG_TRACE_SIGNAL  "# signal="
#define BG_TRACE_RATE    "# rate_hz="
#define BG_TRACE_SOURCE  "# source="
#define BG_TRACE_TEXT_MAX 255

/* The identifiers and source are UTF 8 strings, each with a final zero. */
typedef struct {
    char patient[BG_TRACE_TEXT_MAX + 1];
    char signal[BG_TRACE_TEXT_MAX + 1];
    char source[BG_TRACE_TEXT_MAX + 1];
    double rate_hz;
} bg_trace_header_t;
#endif
