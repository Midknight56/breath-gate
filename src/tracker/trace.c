#include "trace.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

static int read_line(FILE *input, char **line, size_t *capacity)
{
    ssize_t bytes = getline(line, capacity, input);
    if (bytes < 0)
        return feof(input) && !ferror(input) ? 0 : -1;
    if (memchr(*line, 0, (size_t)bytes))
        return -1;
    if (bytes && (*line)[bytes - 1] == '\n') {
        --bytes;
        if (bytes && (*line)[bytes - 1] == '\r')
            --bytes;
    }
    (*line)[bytes] = '\0';
    return 1;
}

static int valid_utf8(const unsigned char *text)
{
    while (*text) {
        unsigned byte = *text++;
        if (byte < 0x80)
            continue;
        if (byte < 0xc2 || byte > 0xf4)
            return 0;
        unsigned continuation = byte < 0xe0 ? 1 : byte < 0xf0 ? 2 : 3;
        unsigned low = byte == 0xe0 ? 0xa0 : byte == 0xf0 ? 0x90 : 0x80;
        unsigned high = byte == 0xed ? 0x9f : byte == 0xf4 ? 0x8f : 0xbf;
        if (*text < low || *text > high)
            return 0;
        ++text;
        while (--continuation) {
            if (*text < 0x80 || *text > 0xbf)
                return 0;
            ++text;
        }
    }
    return 1;
}

static const char *field(const char *line, const char *prefix)
{
    size_t length = strlen(prefix);
    return strncmp(line, prefix, length) == 0 ? line + length : "";
}

static int read_text(const char *line, const char *prefix, char *out)
{
    const char *value = field(line, prefix);
    size_t length = strlen(value);
    if (!length || length > BG_TRACE_TEXT_MAX || strchr(value, '\r') ||
        !valid_utf8((const unsigned char *)value))
        return -1;
    memcpy(out, value, length + 1);
    return 0;
}

static int digit(char ch)
{
    return ch >= '0' && ch <= '9';
}

static int read_decimal(const char *text, double *out)
{
    const char *p = text;
    if (*p == '+' || *p == '-')
        ++p;
    int has_digit = digit(*p);
    while (digit(*p))
        ++p;
    if (*p == '.') {
        ++p;
        has_digit |= digit(*p);
        while (digit(*p))
            ++p;
    }
    if (!has_digit)
        return -1;
    if (*p == 'e' || *p == 'E') {
        ++p;
        if (*p == '+' || *p == '-')
            ++p;
        if (!digit(*p))
            return -1;
        while (digit(*p))
            ++p;
    }
    if (*p)
        return -1;
    char *end;
    *out = strtod(text, &end);
    return *end || !isfinite(*out) ? -1 : 0;
}

int tracker_trace_read(FILE *input, tracker_trace_t *trace)
{
    *trace = (tracker_trace_t){0};
    char *line = NULL;
    size_t capacity = 0;
    size_t allocated = 0;
    int result = -1;
    if (read_line(input, &line, &capacity) != 1 ||
        read_text(line, BG_TRACE_PATIENT, trace->header.patient) != 0 ||
        read_line(input, &line, &capacity) != 1 ||
        read_text(line, BG_TRACE_SIGNAL, trace->header.signal) != 0 ||
        read_line(input, &line, &capacity) != 1 ||
        read_decimal(field(line, BG_TRACE_RATE), &trace->header.rate_hz) != 0 ||
        trace->header.rate_hz <= 0 ||
        read_line(input, &line, &capacity) != 1 ||
        read_text(line, BG_TRACE_SOURCE, trace->header.source) != 0)
        goto done;

    int line_status;
    while ((line_status = read_line(input, &line, &capacity)) == 1) {
        double value;
        if (read_decimal(line, &value) != 0 || trace->count == UINT32_MAX)
            goto done;
        if (trace->count == allocated) {
            size_t limit = SIZE_MAX / sizeof(*trace->values);
            size_t next = allocated ? (allocated > limit / 2 ? limit : allocated * 2) : 256;
            if (next == allocated)
                goto done;
            double *values = realloc(trace->values, next * sizeof(*values));
            if (!values)
                goto done;
            trace->values = values;
            allocated = next;
        }
        trace->values[trace->count++] = value;
    }
    if (line_status == 0 && trace->count)
        result = 0;

done:
    free(line);
    if (result)
        tracker_trace_free(trace);
    return result;
}

void tracker_trace_free(tracker_trace_t *trace)
{
    free(trace->values);
    *trace = (tracker_trace_t){0};
}

uint64_t tracker_offset_ns(size_t index, double rate_hz)
{
    long double offset = roundl((long double)index * 1000000000.0L / rate_hz);
    return offset >= 0 && offset < 0x1p64L ? (uint64_t)offset : UINT64_MAX;
}
