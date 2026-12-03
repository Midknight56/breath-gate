#include "bg_msgs.h"
#include "bg_wait.h"
#include "bg_prio.h"
#include "trace.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <time.h>

#define PREDICTOR_NAME "breath-predictor"

static void forward_sample(int *predictor, const bg_sample_t *sample)
{
    /* Leave time for the next reading even at 66 readings per second. */
    const uint64_t wait_ns = UINT64_C(5000000);
    if (TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY,
                     NULL, &wait_ns, NULL) != -1 &&
        MsgSend(*predictor, sample, sizeof(*sample), NULL, 0) != -1)
        return;
    if (errno == ETIMEDOUT)
        return; /* Try the next reading on the same connection after a pause. */
    perror("send sample to predictor");
    name_close(*predictor);
    *predictor = -1;
}

/* With a predictor, each sample goes to the gate first, then a copy goes to the predictor.
 * The predictor is off the decision path: if it fails, the gate keeps its samples. */
static int send_samples(const tracker_trace_t *trace, double single, int with_predictor)
{
    int connection = bg_name_open_wait(BG_GATE_NAME, BG_START_WAIT_MS);
    if (connection == -1) {
        perror("open gate");
        return 1;
    }
    int predictor = -1;
    if (with_predictor) {
        predictor = bg_name_open_wait(PREDICTOR_NAME, BG_START_WAIT_MS);
        if (predictor == -1) {
            perror("open predictor");
            name_close(connection);
            return 1;
        }
    }
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
        perror("sample clock");
        name_close(connection);
        return 1;
    }
    const uint64_t ns_per_second = 1000000000;
    uint64_t start = (uint64_t)now.tv_sec * ns_per_second + now.tv_nsec;
    size_t count = trace ? trace->count : 1;
    int result = 0;
    if (trace && tracker_offset_ns(count - 1, trace->header.rate_hz) >= UINT64_MAX - start) {
        fprintf(stderr, "Trace duration is out of range\n");
        result = 2;
        goto done;
    }
    for (size_t index = 0; index < count; ++index) {
        uint64_t capture = start;
        if (trace) {
            capture += tracker_offset_ns(index, trace->header.rate_hz);
            struct timespec deadline = {
                .tv_sec = (time_t)(capture / ns_per_second),
                .tv_nsec = (long)(capture % ns_per_second)
            };
            int error;
            do {
                error = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, NULL);
            } while (error == EINTR);
            if (error) {
                errno = error;
                perror("wait for sample");
                result = 1;
                break;
            }
        }
        bg_sample_t sample = {
            .header = {BG_MSG_SAMPLE, BG_WIRE_VERSION, 0},
            .sequence = (uint32_t)(index + 1),
            .quality = BG_QUALITY_GOOD,
            .value_mm = trace ? trace->values[index] : single,
            .capture_ns = capture
        };
        if (MsgSend(connection, &sample, sizeof(sample), NULL, 0) == -1) {
            perror("send sample");
            result = 1;
            break;
        }
        if (predictor != -1)
            forward_sample(&predictor, &sample);
    }
    if (trace && !result)
        printf("Tracker sent %zu samples at %.17g per second\n", count, trace->header.rate_hz);

done:
    if (predictor != -1)
        name_close(predictor);
    name_close(connection);
    return result;
}

int main(int argc, char **argv)
{
    int priority_error = bg_set_priority(BG_PRIO_TRACKER);
    if (priority_error) {
        fprintf(stderr, "Set tracker priority: %s\n", strerror(priority_error));
        return 1;
    }
    int with_predictor = argc == 4 && strcmp(argv[3], "--predictor") == 0;
    if ((argc == 3 || with_predictor) && strcmp(argv[1], "--trace") == 0) {
        FILE *file = fopen(argv[2], "r");
        if (!file) {
            perror(argv[2]);
            return 2;
        }
        tracker_trace_t trace;
        int status = tracker_trace_read(file, &trace);
        fclose(file);
        if (status) {
            fprintf(stderr, "Invalid trace: %s\n", argv[2]);
            return 2;
        }
        int result = send_samples(&trace, 0, with_predictor);
        tracker_trace_free(&trace);
        return result;
    }
    if (argc == 2 && strcmp(argv[1], "--trace") != 0) {
        char *end;
        errno = 0;
        double value = strtod(argv[1], &end);
        if (errno || end == argv[1] || *end || !isfinite(value)) {
            fprintf(stderr, "Expected a finite position in millimetres\n");
            return 2;
        }
        return send_samples(NULL, value, 0);
    }
    fprintf(stderr, "Usage: tracker-in value_mm | tracker-in --trace file [--predictor]\n");
    return 2;
}
