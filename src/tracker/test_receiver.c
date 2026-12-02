#include "bg_msgs.h"
#include "trace.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <sys/dispatch.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>
#include <time.h>

static int check_replay(int channel, const tracker_trace_t *trace)
{
    size_t count = 0, over_2ms = 0;
    uint64_t first_capture = 0, first_arrival = 0, previous_arrival = 0;
    while (count < trace->count) {
        union {
            struct _pulse pulse;
            bg_sample_t sample;
            uint16_t type;
        } message;
        struct _msg_info info;
        int id = MsgReceive(channel, &message, sizeof(message), &info);
        if (id == -1) {
            if (errno == EINTR)
                continue;
            perror("receive sample");
            return 1;
        }
        if (id == 0) {
            if (message.pulse.code == _PULSE_CODE_DISCONNECT)
                ConnectDetach(message.pulse.scoid);
            continue;
        }
        if (info.msglen >= (int)sizeof(message.type) && message.type == _IO_CONNECT) {
            MsgReply(id, EOK, NULL, 0);
            continue;
        }
        struct timespec now;
        if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
            MsgError(id, EIO);
            return 1;
        }
        uint64_t arrival = (uint64_t)now.tv_sec * 1000000000 + now.tv_nsec;
        const bg_sample_t *sample = &message.sample;
        if (info.srcmsglen != sizeof(*sample) || info.msglen != sizeof(*sample) ||
            sample->header.type != BG_MSG_SAMPLE || sample->header.version != BG_WIRE_VERSION ||
            sample->header.reserved || sample->quality != BG_QUALITY_GOOD ||
            sample->sequence != count + 1 || sample->value_mm != trace->values[count]) {
            fprintf(stderr, "Unexpected sample at index %zu\n", count);
            MsgError(id, EINVAL);
            return 1;
        }
        uint64_t offset = tracker_offset_ns(count, trace->header.rate_hz);
        if (!count) {
            first_capture = sample->capture_ns;
            first_arrival = arrival;
        } else {
            uint64_t gap = offset - tracker_offset_ns(count - 1, trace->header.rate_hz);
            if (fabs((double)(arrival - previous_arrival) - (double)gap) > 2000000)
                ++over_2ms;
        }
        if (sample->capture_ns != first_capture + offset || arrival < sample->capture_ns) {
            fprintf(stderr, "Unexpected sample schedule at index %zu\n", count);
            MsgError(id, EINVAL);
            return 1;
        }
        previous_arrival = arrival;
        ++count;
        MsgReply(id, EOK, NULL, 0);
    }
    double expected = (double)tracker_offset_ns(count - 1, trace->header.rate_hz);
    if (fabs((double)(previous_arrival - first_arrival) - expected) > expected * 0.01) {
        fprintf(stderr, "Replay count arrived outside the 1%% cadence tolerance\n");
        return 1;
    }
    printf("PASS: signal %s, %.17g per second, %zu received, %zu gaps off by over 2 ms\n",
           trace->header.signal, trace->header.rate_hz, count, over_2ms);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    FILE *input = fopen(argv[1], "r");
    if (!input) {
        perror(argv[1]);
        return 2;
    }
    tracker_trace_t trace;
    int status = tracker_trace_read(input, &trace);
    fclose(input);
    if (status)
        return 2;
    name_attach_t *gate = name_attach(NULL, BG_GATE_NAME, 0);
    if (!gate) {
        perror("attach sample receiver");
        tracker_trace_free(&trace);
        return 1;
    }
    status = check_replay(gate->chid, &trace);
    name_detach(gate, 0);
    tracker_trace_free(&trace);
    return status;
}
