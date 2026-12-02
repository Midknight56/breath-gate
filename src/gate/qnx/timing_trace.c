#include "bg_msgs.h"

#include <errno.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/dispatch.h>
#include <time.h>

#define NS_PER_SECOND UINT64_C(1000000000)
#define SAMPLE_STEP_NS UINT64_C(25000000)

static const bg_mm_t trace[] = {5, 5, 2, 2, 2, 0, -2, -2, -4, -4};
enum { SAMPLE_COUNT = sizeof(trace) / sizeof(trace[0]), BEAM_ON_STEP = 2, BEAM_OFF_STEP = 8 };

static bool read_state(int connection, bg_state_t *state)
{
    const bg_header_t request = {BG_MSG_STATE, BG_WIRE_VERSION, 0};
    *state = (bg_state_t){0};
    if (MsgSend(connection, &request, sizeof(request), state, sizeof(*state)) != 0 ||
        state->header.type != BG_MSG_STATE || state->header.version != BG_WIRE_VERSION ||
        state->header.reserved) {
        fputs("Could not read controller state\n", stderr);
        return false;
    }
    return true;
}

static uint64_t ns_since_start(struct timespec stamp)
{
    return (uint64_t)stamp.tv_sec * NS_PER_SECOND + stamp.tv_nsec;
}

static bool wait_for_sample(uint64_t deadline_ns)
{
    struct timespec deadline = {deadline_ns / NS_PER_SECOND, deadline_ns % NS_PER_SECOND};
    int error;
    do {
        error = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, NULL);
    } while (error == EINTR);
    if (error) {
        fputs("Could not pace the test trace\n", stderr);
        return false;
    }
    return true;
}

static bool replay(int connection, FILE *expected)
{
    bg_state_t state;
    if (!read_state(connection, &state))
        return false;
    if (state.mode != BG_MODE_AMPLITUDE || state.low_mm != -3 || state.high_mm != 3 ||
        state.beam_on || state.counters.samples) {
        fputs("Timing test needs a fresh controller with the default amplitude window\n", stderr);
        return false;
    }

    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
        perror("Start the test trace");
        return false;
    }
    uint64_t deadline = ns_since_start(now);
    for (unsigned step = 0; step < SAMPLE_COUNT; ++step) {
        if (!wait_for_sample(deadline))
            return false;
        if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
            perror("Stamp the test sample");
            return false;
        }
        const bg_sample_t sample = {
            .header = {BG_MSG_SAMPLE, BG_WIRE_VERSION, 0},
            .sequence = step + 1,
            .quality = BG_QUALITY_GOOD,
            .capture_ns = ns_since_start(now),
            .value_mm = trace[step]
        };
        if (MsgSend(connection, &sample, sizeof(sample), NULL, 0) != 0) {
            perror("Send the test sample");
            return false;
        }
        if ((step == BEAM_ON_STEP || step == BEAM_OFF_STEP) &&
            fprintf(expected, "%" PRIu64 ",%u\n", sample.capture_ns,
                    (unsigned)(step == BEAM_ON_STEP)) < 0) {
            perror("Write the expected transition");
            return false;
        }
        deadline = sample.capture_ns + SAMPLE_STEP_NS;
    }
    if (!read_state(connection, &state))
        return false;
    if (state.beam_on || state.counters.samples != SAMPLE_COUNT) {
        fputs("Controller state does not match the completed trace\n", stderr);
        return false;
    }
    return true;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s expected.csv\n", argv[0]);
        return EXIT_FAILURE;
    }
    int connection = name_open(BG_GATE_NAME, 0);
    if (connection == -1) {
        perror("Open the controller");
        return EXIT_FAILURE;
    }
    FILE *expected = fopen(argv[1], "wx");
    if (!expected) {
        perror("Create the expected transitions");
        name_close(connection);
        return EXIT_FAILURE;
    }
    bool complete = replay(connection, expected);
    if (fclose(expected) == EOF) {
        perror("Close the expected transitions");
        complete = false;
    }
    name_close(connection);
    if (!complete)
        remove(argv[1]);
    return complete ? EXIT_SUCCESS : EXIT_FAILURE;
}
