#include "bg_msgs.h"
#include "beam_status.h"
#include "trace.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { TRACE_COUNT = 200 };
static const uint64_t ns_per_second = UINT64_C(1000000000);
static const uint64_t ns_per_ms = UINT64_C(1000000);
static unsigned sequence;
static int gate = -1;
static pid_t child = -1;

static void check(int result, const char *description)
{
    if (!result) {
        fprintf(stderr, "T4: %s (errno %d, sample %u)\n", description, errno, sequence);
        exit(EXIT_FAILURE);
    }
}

static uint64_t now_ns(void)
{
    struct timespec now;
    check(clock_gettime(CLOCK_MONOTONIC, &now) == 0, "read test clock");
    return (uint64_t)now.tv_sec * ns_per_second + now.tv_nsec;
}

static void wait_until(uint64_t ns)
{
    struct timespec deadline = {ns / ns_per_second, ns % ns_per_second};
    int status;
    do {
        status = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, NULL);
    } while (status == EINTR);
    check(status == 0, "wait for test step");
}

static int beam_on(void)
{
    int fd = open(BG_BEAM_PATH, O_RDONLY);
    check(fd >= 0, "open simulated output for reading");
    char text[5];
    ssize_t size = read(fd, text, sizeof(text));
    close(fd);
    int on = size == 3 && !memcmp(text, "ON\n", 3);
    check(on || (size == 4 && !memcmp(text, "OFF\n", 4)), "read simulated output");
    return on;
}

static bg_state_t state(void)
{
    bg_header_t request = {BG_MSG_STATE, BG_WIRE_VERSION, 0};
    bg_state_t reply = {0};
    check(MsgSend(gate, &request, sizeof(request), &reply, sizeof(reply)) == 0,
          "STATE request did not return a snapshot");
    check(reply.header.type == BG_MSG_STATE && reply.header.version == BG_WIRE_VERSION &&
          reply.header.reserved == 0 && reply.mode == BG_MODE_AMPLITUDE &&
          reply.low_mm == -3 && reply.high_mm == 3 && reply.duty_ppm <= 1000000,
          "STATE snapshot format or default window");
    return reply;
}

static void stop_gate(void)
{
    if (gate >= 0) {
        name_close(gate);
        gate = -1;
    }
    if (child > 0) {
        kill(child, SIGTERM);
        while (waitpid(child, NULL, 0) == -1 && errno == EINTR)
            continue;
        child = -1;
    }
}

static void start_gate(void)
{
    child = fork();
    check(child >= 0, "start fresh gate for a recording");
    if (!child) {
        execl("/tmp/gate-core", "gate-core", (char *)NULL);
        _exit(127);
    }
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        gate = name_open(BG_GATE_NAME, 0);
        if (gate >= 0)
            return;
        wait_until(now_ns() + 10 * ns_per_ms);
    }
    check(0, "fresh gate did not start");
}

static bg_sample_t sample(double mm, uint64_t capture)
{
    return (bg_sample_t){
        .header = {BG_MSG_SAMPLE, BG_WIRE_VERSION, 0},
        .sequence = ++sequence, .quality = BG_QUALITY_GOOD,
        .capture_ns = capture, .value_mm = mm
    };
}

static void send_sample(double mm, uint64_t capture)
{
    bg_sample_t message = sample(mm, capture);
    check(MsgSend(gate, &message, sizeof(message), NULL, 0) == 0, "send sample");
}

static void send_prediction(double mm, unsigned related)
{
    bg_prediction_t message = {
        .header = {BG_MSG_PREDICTION, BG_WIRE_VERSION, 0},
        .sequence = related, .delay_ms = 90, .made_ns = now_ns(), .predicted_mm = mm
    };
    check(MsgSend(gate, &message, sizeof(message), NULL, 0) == 0, "send prediction");
}

static void check_journal(const char *path)
{
    FILE *file = fopen(path, "r");
    check(file != NULL, "open transition journal before a STATE read");
    uint64_t last = 0, time;
    unsigned enabled, reason, rows = 0;
    unsigned last_enabled = 0;
    while (fscanf(file, "%" SCNu64 ",%u,%u\n", &time, &enabled, &reason) == 3) {
        check(time >= last && enabled <= 1 && last_enabled != enabled &&
              (enabled ? reason == BG_HOLD_NONE : reason != BG_HOLD_NONE),
              "journal transition order or reason");
        last = time;
        last_enabled = enabled;
        ++rows;
    }
    check(feof(file) && rows == 2 && last_enabled == 0 && reason == BG_HOLD_STALE_SAMPLE,
          "journal did not record the idle expiry");
    fclose(file);
}

static void check_requests(const char *journal)
{
    bg_state_t startup = state();
    check(!startup.beam_on && !beam_on() && startup.hold_reason == BG_HOLD_STALE_SAMPLE &&
          startup.counters.samples == 0 && startup.counters.permits == 0, "startup hold");
    bg_header_t bad_state = {BG_MSG_STATE, BG_WIRE_VERSION, 1};
    check(MsgSend(gate, &bad_state, sizeof(bad_state), NULL, 0) == -1 && errno == EINVAL,
          "reserved STATE field must be rejected");
    check(MsgSend(gate, &bad_state, sizeof(bad_state) - 1, NULL, 0) == -1 && errno == EMSGSIZE,
          "short STATE request must be rejected");
    send_sample(-3, now_ns());
    bg_state_t fresh = state();
    check(fresh.beam_on && beam_on() && fresh.hold_reason == BG_HOLD_NONE &&
          fresh.counters.accepted == 1 && fresh.counters.permits == 1, "fresh lower edge");
    check(state().counters.permits == 1, "STATE must not renew the permit");
    wait_until(now_ns() + 200 * ns_per_ms);
    check(!beam_on(), "simulated output expired with no input");
    check_journal(journal);
    bg_state_t idle = state();
    check(!idle.beam_on && idle.hold_reason == BG_HOLD_STALE_SAMPLE &&
          idle.counters.stale == 1 && idle.counters.transitions == 2 &&
          idle.counters.permits == fresh.counters.permits, "idle STATE");

    send_sample(0, now_ns() - 500 * ns_per_ms);
    check(!beam_on() && state().counters.held == 1, "stale sample must hold");
    send_sample(3, now_ns());
    send_prediction(9, sequence + 1);
    check(beam_on(), "prediction for another sample changed the beam");
    send_prediction(9, sequence);
    check(!beam_on() && state().hold_reason == BG_HOLD_PREDICTOR_DISAGREES,
          "matching prediction did not hold");
    check(state().counters.predictions == 2, "prediction count");
    send_sample(9, now_ns());
    send_prediction(0, sequence);
    check(!beam_on(), "prediction opened outside the measured window");
    puts("T4: idle expiry, transition journal, stale inputs, predictions and STATE pass");
}

static void check_reader(void)
{
    struct passwd *reader = getpwnam("nobody");
    uid_t uid = reader ? reader->pw_uid : 65534;
    gid_t gid = reader ? reader->pw_gid : 65534;
    check(uid != 0 && setgroups(0, NULL) == 0 && setgid(gid) == 0 &&
          setuid(uid) == 0 && geteuid() == uid, "drop to console identity");
    gate = name_open(BG_GATE_NAME, 0);
    check(gate >= 0 && !state().beam_on && !beam_on(), "console reads STATE and output");
    bg_header_t permit = {BG_MSG_PERMIT, BG_WIRE_VERSION, 0};
    check(MsgSend(gate, &permit, sizeof(permit), NULL, 0) == -1 && errno == ENOSYS,
          "console could send a permit through the gate");
    bg_sample_t input = sample(0, now_ns());
    check(MsgSend(gate, &input, sizeof(input), NULL, 0) == -1 && errno == EACCES,
          "console could send a sample through the gate");
    bg_prediction_t prediction = {.header = {BG_MSG_PREDICTION, BG_WIRE_VERSION, 0}};
    check(MsgSend(gate, &prediction, sizeof(prediction), NULL, 0) == -1 && errno == EACCES,
          "console could send a prediction through the gate");
    check(open(BG_BEAM_PATH, O_WRONLY) == -1 && errno == EACCES,
          "console could open the simulated output for writing");
    int fd = open(BG_BEAM_PATH, O_RDONLY);
    bg_permit_t grant = {.valid_ms = 40};
    check(fd >= 0 && devctl(fd, BG_DCMD_PERMIT, &grant, sizeof(grant), NULL) == EBADF &&
          !beam_on(), "console could grant via read access");
    close(fd);
    name_close(gate);
    puts("T4: console reads STATE and cannot issue a permit");
}

static int inside_window(double mm)
{
    return mm >= -3 && mm <= 3;
}

static int expected_duty(unsigned on, size_t steps, double rate)
{
    return rate == 25 ? on == 0 : on * 10 >= steps * 3 && on * 2 <= steps;
}

/* Use slices with no trough or jump so the duty check isolates the window. */
static size_t duty_slice(const tracker_trace_t *trace, size_t steps)
{
    unsigned inside = 0;
    size_t falling = 0, rising = 0, jump = 0;
    for (size_t i = 0; i < trace->count; ++i) {
        inside += inside_window(trace->values[i]);
        if (i) {
            double change = trace->values[i] - trace->values[i - 1];
            if (change < 0)
                falling = i;
            if (change > 0 && rising <= falling)
                rising = falling;
            if (change < -5 || change > 5)
                jump = i;
        }
        if (i >= steps)
            inside -= inside_window(trace->values[i - steps]);
        if (i + 1 < steps)
            continue;
        size_t start = i + 1 - steps;
        if (rising <= start && jump <= start &&
            expected_duty(inside, steps, trace->header.rate_hz))
            return start;
    }
    return trace->count;
}

static void check_duty(const tracker_trace_t *trace, const char *path, size_t first,
                       size_t steps)
{
    send_sample(0, 0);
    uint64_t start = now_ns();
    unsigned on = 0;
    for (size_t step = 0; step < steps; ++step) {
        double mm = trace->values[first + step];
        uint64_t capture = start + tracker_offset_ns(step, trace->header.rate_hz);
        wait_until(capture);
        send_sample(mm, capture);
        int observed = beam_on();
        check(observed == inside_window(mm), "paced replay differs from the window");
        on += observed;
    }
    wait_until(start + tracker_offset_ns(steps, trace->header.rate_hz));
    send_sample(0, 0);
    check(!beam_on() && expected_duty(on, steps, trace->header.rate_hz),
          "paced duty outside the expected range");
    printf("T4: %s, step %zu, %.0f samples per second, %u/%zu open steps"
           " (expected %s percent)\n", path, first, trace->header.rate_hz, on, steps,
           trace->header.rate_hz == 25 ? "0" : "30 to 50");
}

static void check_traces(int paced)
{
    unsigned traces = 0, rates[2] = {0};
    int duty_checked[2] = {0};
    uint64_t samples = 0, allowed = 0, observed = 0;
    int reader = open(BG_BEAM_PATH, O_RDONLY);
    check(reader >= 0, "open output status reader");
    FILE *list = fopen("gate.tsv", "r");
    check(list != NULL, "open trace list");
    char line[1024], paths[TRACE_COUNT][256];
    check(fgets(line, sizeof(line), list) &&
          strcmp(line, "signal\tpatient\tset\trate_hz\tsamples\tpath\n") == 0,
          "read trace list header");
    while (fgets(line, sizeof(line), list)) {
        char set[16], path[256], extra;
        unsigned rate;
        size_t count;
        check(sscanf(line, "%*[^\t]\t%*[^\t]\t%15s%u%zu%255s %c",
                     set, &rate, &count, path, &extra) == 4 &&
              !strcmp(set, "test") && (rate == 25 || rate == 66) && traces < TRACE_COUNT,
              "trace list entry");
        for (unsigned i = 0; i < traces; ++i)
            check(strcmp(path, paths[i]) != 0, "duplicate trace");
        strcpy(paths[traces++], path);
        FILE *input = fopen(path, "r");
        tracker_trace_t trace;
        check(input && tracker_trace_read(input, &trace) == 0, "load real trace");
        fclose(input);
        check(trace.count == count && trace.header.rate_hz == rate &&
              !strcmp(trace.header.source, "RespDB"), "trace differs from list");
        int rate_index = rate == 66;
        ++rates[rate_index];

        if (paced && !duty_checked[rate_index]) {
            size_t steps = rate * 2;
            size_t first = duty_slice(&trace, steps);
            if (first < trace.count) {
                check_duty(&trace, path, first, steps);
                duty_checked[rate_index] = 1;
            }
        }
        if (!paced) {
            start_gate();
            for (size_t i = 0; i < trace.count; ++i) {
                double mm = trace.values[i];
                send_sample(mm, now_ns());
                int inside = inside_window(mm);
                beam_status_t output;
                check(devctl(reader, BEAM_DCMD_STATUS, &output, sizeof(output), NULL) == EOK,
                      "observe output status after a replay step");
                unsigned on = output.enabled;
                if (on && !inside)
                    fprintf(stderr, "T4: %s, step %zu, %.6f mm\n", path, i, mm);
                check(!on || inside, "beam opened outside the amplitude window");
                allowed += inside;
                observed += on;
            }
            stop_gate();
        }
        samples += trace.count;
        tracker_trace_free(&trace);
        if (!paced && traces % 50 == 0)
            printf("T4: checked %u of %d traces\n", traces, TRACE_COUNT);
    }
    fclose(list);
    close(reader);
    check(traces == TRACE_COUNT && rates[0] == 100 && rates[1] == 100, "trace total");
    if (paced) {
        check(duty_checked[0] && duty_checked[1], "eligible paced duty slice at each rate");
        return;
    }
    check(allowed > 0 && observed > 0, "trace replay never showed an open beam");
    printf("T4: %u real traces, %" PRIu64 " samples, zero on outside the window\n",
           traces, samples);
    printf("T4: fast replay open steps %" PRIu64 " of %" PRIu64
           " in band, %" PRIu64 " steps total\n", observed, allowed, samples);
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    check(argc == 2 || argc == 3, "expected journal path or reader");
    if (!strcmp(argv[1], "reader")) {
        check_reader();
        return EXIT_SUCCESS;
    }
    if (!strcmp(argv[1], "--sweep")) {
        check(atexit(stop_gate) == 0 && setenv("BG_JOURNAL", "sweep-journal.csv", 1) == 0,
              "prepare fresh gate runs");
        check_traces(0);
        return EXIT_SUCCESS;
    }
    gate = name_open(BG_GATE_NAME, 0);
    check(gate >= 0, "open gate");
    check_requests(argv[1]);
    if (argc == 3) {
        check(!strcmp(argv[2], "--traces"), "unknown argument");
        check_traces(1);
    }
    name_close(gate);
    return EXIT_SUCCESS;
}
