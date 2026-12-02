#include "trace.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int load(const char *text, tracker_trace_t *trace)
{
    FILE *input = tmpfile();
    assert(input);
    assert(fputs(text, input) >= 0);
    rewind(input);
    int result = tracker_trace_read(input, trace);
    assert(fclose(input) == 0);
    return result;
}

int main(void)
{
    tracker_trace_t trace;
    assert(load("# patient=p\n# signal=s\n# rate_hz=25\n# source=synthetic\n"
                "0.125\n-0.375\n", &trace) == 0);
    assert(strcmp(trace.header.patient, "p") == 0);
    assert(strcmp(trace.header.signal, "s") == 0);
    assert(strcmp(trace.header.source, "synthetic") == 0);
    assert(trace.header.rate_hz == 25 && trace.count == 2);
    assert(trace.values[0] == 0.125 && trace.values[1] == -0.375);
    assert(tracker_offset_ns(1, 25) == 40000000);
    assert(tracker_offset_ns(24, 25) == 960000000);
    tracker_trace_free(&trace);

    assert(load("# patient=p\r\n# signal=s\r\n# rate_hz=66\r\n"
                "# source=synthetic\r\n+1.25e-1\r\n-.375", &trace) == 0);
    assert(trace.header.rate_hz == 66 && trace.count == 2);
    assert(trace.values[0] == 0.125 && trace.values[1] == -0.375);
    assert(tracker_offset_ns(1, 66) == 15151515);
    assert(tracker_offset_ns(4, 66) == 60606061);
    assert(tracker_offset_ns(66, 66) == 1000000000);
    tracker_trace_free(&trace);
    puts("PASS: 25 and 66 sample rates and fractional positions");

    assert(load("# patient=p\n# signal=s\n# rate_hz=66\n", &trace) != 0);
    assert(load("# patient=p\n# signal=s\n# rate_hz=66\n# source=synthetic\n",
                &trace) != 0);
    assert(load("# patient=p\n# signal=s\n# rate_hz=66\n# source=synthetic\n"
                "0.125\n1e", &trace) != 0);
    assert(load("# patient=p\n# signal=s\n# rate_hz=66\n# source=synthetic\n"
                "0x1p0\n", &trace) != 0);
    assert(load("# patient=p\n# signal=s\n# rate_hz=66\n# source=synthetic\n"
                "0.125\n\n", &trace) != 0);
    assert(load("# patient=\xc0\xaf\n# signal=s\n# rate_hz=66\n"
                "# source=synthetic\n0.125\n", &trace) != 0);
    puts("PASS: truncated and invalid traces rejected");
    return 0;
}
