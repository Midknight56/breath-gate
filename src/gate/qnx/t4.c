#include "bg_msgs.h"
#include "beam_status.h"
#include "t4_clock.h"
#include "trace.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <math.h>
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

enum { TRACE_COUNT = 200, MODE_TRACES_PER_RATE = 10, SLICE_SECONDS = 60, PREDICTION_MS = 90 };
static const uint64_t ns_per_second = UINT64_C(1000000000);
static const uint64_t ns_per_ms = UINT64_C(1000000);
static unsigned sequence;
static int gate = -1;
static pid_t child = -1;

enum replay_mode { WALL_CLOCK, AMPLITUDE, PHASE, REQUIRE_PREDICTION };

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

static bg_state_t state_in_mode(enum bg_mode mode)
{
    bg_header_t request = {BG_MSG_STATE, BG_WIRE_VERSION, 0};
    bg_state_t reply = {0};
    check(MsgSend(gate, &request, sizeof(request), &reply, sizeof(reply)) == 0,
          "STATE request did not return a snapshot");
    check(reply.header.type == BG_MSG_STATE && reply.header.version == BG_WIRE_VERSION &&
          reply.header.reserved == 0 && reply.mode == (unsigned)mode &&
          reply.low_mm == -3 && reply.high_mm == 3 && reply.duty_ppm <= 1000000,
          "STATE snapshot format or default window");
    return reply;
}

static bg_state_t state(void)
{
    return state_in_mode(BG_MODE_AMPLITUDE);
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

static void start_gate(enum replay_mode mode)
{
    child = fork();
    check(child >= 0, "start fresh gate for a recording");
    if (!child) {
        if (mode == WALL_CLOCK)
            execl("/tmp/gate-core", "gate-core", (char *)NULL);
        else {
            const char *option = mode == PHASE ? "--phase" :
                                 mode == REQUIRE_PREDICTION ? "--require-prediction" : NULL;
            execl("/tmp/gate-core-test", "gate-core-test", "--test-clock", option, (char *)NULL);
        }
        _exit(127);
    }
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        gate = name_open(BG_GATE_NAME, 0);
        if (gate >= 0) {
            state_in_mode(mode == PHASE ? BG_MODE_PHASE : BG_MODE_AMPLITUDE);
            return;
        }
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

static void send_prediction_at(double mm, unsigned related, uint64_t made)
{
    bg_prediction_t message = {
        .header = {BG_MSG_PREDICTION, BG_WIRE_VERSION, 0},
        .sequence = related, .delay_ms = PREDICTION_MS, .made_ns = made, .predicted_mm = mm
    };
    check(MsgSend(gate, &message, sizeof(message), NULL, 0) == 0, "send prediction");
}

static void send_prediction(double mm, unsigned related)
{
    send_prediction_at(mm, related, now_ns());
}

static int advance_clock(uint64_t now)
{
    t4_clock_t message = {{T4_MSG_ADVANCE_CLOCK, BG_WIRE_VERSION, 0}, now};
    return MsgSend(gate, &message, sizeof(message), NULL, 0);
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
    check(advance_clock(now_ns()) == -1 && errno == ENOSYS,
          "normal gate must reject a clock advance");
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

static void check_reader(int test_clock)
{
    struct passwd *writer = getpwnam("qnxuser");
    check(writer != NULL, "find beam writer account");
    uid_t writer_uid = writer->pw_uid;
    struct passwd *reader = getpwnam("user1");
    check(reader != NULL, "find stock console account");
    uid_t uid = reader->pw_uid;
    gid_t gid = reader->pw_gid;
    check(uid != 0 && uid != writer_uid && setgroups(0, NULL) == 0 && setgid(gid) == 0 &&
          setuid(uid) == 0 && geteuid() == uid, "drop to console identity");
    gate = name_open(BG_GATE_NAME, 0);
    check(gate >= 0 && !state().beam_on && !beam_on(), "console reads STATE and output");
    if (test_clock)
        check(advance_clock(ns_per_second) == -1 && errno == EACCES,
              "console could advance the replay clock");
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
    puts(test_clock ? "T4: user1 cannot advance the replay clock or issue a permit" :
                      "T4: user1 reads STATE and cannot issue a permit");
}

static void check_replay_clock(void)
{
    const uint64_t capture = ns_per_second;
    start_gate(AMPLITUDE);
    send_sample(0, capture);
    check(state().beam_on && beam_on(), "replay sample starts a permit");
    check(advance_clock(capture + 99 * ns_per_ms) == 0 && state().beam_on,
          "replay permit lasts until its deadline");
    check(advance_clock(capture + 100 * ns_per_ms) == 0 && !state().beam_on && !beam_on(),
          "replay permit expires at its deadline");
    check(advance_clock(capture + 101 * ns_per_ms) == 0 &&
          state().counters.stale == 1 && state().hold_reason == BG_HOLD_STALE_SAMPLE,
          "replay sample goes stale after its deadline");
    check(advance_clock(capture) == -1 && errno == EINVAL, "replay clock cannot go backwards");
    send_sample(0, capture + ns_per_second);
    check(state().beam_on && beam_on(), "fresh sample after replay gap");
    send_sample(0, capture + 1);
    check(!state().beam_on && !beam_on(), "old sample cannot wind the replay clock back");
    stop_gate();

    start_gate(REQUIRE_PREDICTION);
    send_sample(0, capture);
    check(!beam_on(), "replay waits for a required prediction");
    send_prediction_at(0, sequence, capture);
    check(state().beam_on && beam_on(), "fresh prediction starts a replay permit");
    check(advance_clock(capture + 89 * ns_per_ms) == 0 && state().beam_on,
          "required prediction permit lasts to its horizon");
    check(advance_clock(capture + 90 * ns_per_ms) == 0 &&
          state().hold_reason == BG_HOLD_PREDICTOR_DISAGREES && !beam_on(),
          "required prediction permit expires at its horizon");
    stop_gate();
    puts("T4: replay clock controls sample age and both permit deadlines");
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

static void check_duty(const tracker_trace_t *trace, const char *path, size_t first)
{
    start_gate(WALL_CLOCK);
    size_t quick_steps = (unsigned)trace->header.rate_hz * 2;
    size_t steps = (unsigned)trace->header.rate_hz * SLICE_SECONDS;
    uint64_t start = now_ns();
    unsigned on = 0, quick_on = 0;
    for (size_t step = 0; step < steps; ++step) {
        double mm = trace->values[first + step];
        uint64_t capture = start + tracker_offset_ns(step, trace->header.rate_hz);
        wait_until(capture);
        send_sample(mm, capture);
        int observed = beam_on();
        check(!observed || inside_window(mm), "paced replay opened outside the window");
        if (step < quick_steps) {
            check(observed == inside_window(mm), "paced replay differs from the window");
            quick_on += observed;
        }
        on += observed;
    }
    wait_until(start + tracker_offset_ns(steps, trace->header.rate_hz));
    send_sample(0, 0);
    check(!beam_on() && expected_duty(quick_on, quick_steps, trace->header.rate_hz),
          "paced opening steps outside the expected range");
    check(trace->header.rate_hz == 25 ? on == 0 : on > 0,
          "paced 60 second duty did not match the expected opening behavior");
    stop_gate();
    printf("T4: %s, step %zu, %.0f samples per second, 60 seconds, "
           "%u/%zu open steps (%.2f%% duty), zero open outside the window\n",
           path, first, trace->header.rate_hz, on, steps, 100.0 * on / steps);
}

typedef struct {
    uint64_t inside;
    uint64_t open_inside;
    uint64_t open_outside;
} replay_counts_t;

static int output_enabled(int reader)
{
    beam_status_t output;
    check(devctl(reader, BEAM_DCMD_STATUS, &output, sizeof(output), NULL) == EOK,
          "observe output status after a replay step");
    return output.enabled != 0;
}

static void count_step(replay_counts_t *counts, int inside, int on)
{
    counts->inside += inside;
    counts->open_inside += inside && on;
    counts->open_outside += !inside && on;
}

static void report_replay(const char *label, replay_counts_t counts)
{
    printf("T4: %s: %" PRIu64 "/%" PRIu64 " in window steps open", label,
           counts.open_inside, counts.inside);
    if (counts.inside)
        printf(" (%.2f%%)", 100.0 * counts.open_inside / counts.inside);
    printf(", %" PRIu64 " open outside the window\n", counts.open_outside);
    check(counts.open_outside == 0, "beam opened outside the window");
}

static void calibrate(const tracker_trace_t *trace, const char *path, int reader,
                      replay_counts_t *total)
{
    start_gate(WALL_CLOCK);
    size_t steps = SLICE_SECONDS * (unsigned)trace->header.rate_hz;
    uint64_t start = now_ns();
    replay_counts_t slice = {0};
    for (size_t i = 0; i < steps; ++i) {
        uint64_t capture = start + tracker_offset_ns(i, trace->header.rate_hz);
        wait_until(capture);
        double mm = trace->values[i];
        send_sample(mm, capture);
        count_step(&slice, inside_window(mm), output_enabled(reader));
    }
    wait_until(start + tracker_offset_ns(steps, trace->header.rate_hz));
    stop_gate();
    report_replay(path, slice);
    printf("T4: %.0f samples per second, 60 seconds, %" PRIu64 "/%zu open steps (%.2f%% duty)\n",
           trace->header.rate_hz, slice.open_inside, steps, 100.0 * slice.open_inside / steps);
    total->inside += slice.inside;
    total->open_inside += slice.open_inside;
}

enum trace_run { PACED_DUTY, CALIBRATE, LEGACY_FAST, FAST, REPLAY_PHASE, REPLAY_PREDICTION };

typedef struct {
    uint64_t trough;
    uint64_t period;
    int have_trough;
    int falling;
} phase_window_t;

/* Measure the first two fifths of the cycle between successive troughs. */
static int phase_inside(phase_window_t *phase, const tracker_trace_t *trace, size_t i,
                        uint64_t capture)
{
    if (i == 0)
        return 0;
    double change = trace->values[i] - trace->values[i - 1];
    if (fabs(change) > 5) {
        *phase = (phase_window_t){0};
        return 0;
    }
    if (change < 0)
        phase->falling = 1;
    if (change > 0 && phase->falling) {
        /* The trough is the last low sample before the rise. */
        uint64_t trough = tracker_offset_ns(i - 1, trace->header.rate_hz);
        uint64_t period = phase->have_trough ? trough - phase->trough : 0;
        phase->period = period >= 500 * ns_per_ms && period <= 10 * ns_per_second ? period : 0;
        phase->trough = trough;
        phase->have_trough = 1;
        phase->falling = 0;
    }
    return phase->period && (capture - phase->trough) % phase->period * 5 < phase->period * 2;
}

static void replay_trace(const tracker_trace_t *trace, const char *path, int reader,
                         enum replay_mode mode, replay_counts_t *counts)
{
    start_gate(mode);
    phase_window_t phase = {0};
    double horizon = PREDICTION_MS * trace->header.rate_hz / 1000;
    size_t lookahead = (size_t)horizon;
    double fraction = horizon - lookahead;
    for (size_t i = 0; i < trace->count; ++i) {
        double mm = trace->values[i];
        uint64_t capture = mode == WALL_CLOCK ? now_ns() :
                           tracker_offset_ns(i, trace->header.rate_hz);
        send_sample(mm, capture);
        int inside = mode == PHASE ? phase_inside(&phase, trace, i, capture) : inside_window(mm);
        if (mode == REQUIRE_PREDICTION) {
            check(!output_enabled(reader), "required prediction missing but beam is on");
            if (i + lookahead + 1 < trace->count) {
                double low = trace->values[i + lookahead];
                double high = trace->values[i + lookahead + 1];
                double predicted = low + (high - low) * fraction;
                send_prediction_at(predicted, sequence, capture);
                if (!inside_window(predicted))
                    check(!output_enabled(reader), "required prediction leaves the window");
            }
        }
        int on = output_enabled(reader);
        if (on && !inside && !counts->open_outside)
            fprintf(stderr, "T4: %s, step %zu, %.6f mm\n", path, i, mm);
        count_step(counts, inside, on);
    }
    stop_gate();
}

static void check_traces(enum trace_run run)
{
    unsigned traces = 0, rates[2] = {0};
    int duty_checked[2] = {0};
    unsigned calibrated[2] = {0};
    unsigned replayed[2] = {0};
    replay_counts_t fast = {0}, paced[2] = {{0}};
    uint64_t samples = 0;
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

        if (run == PACED_DUTY && !duty_checked[rate_index]) {
            size_t first = duty_slice(&trace, rate * 2);
            if (trace.count - first >= SLICE_SECONDS * rate) {
                check_duty(&trace, path, first);
                duty_checked[rate_index] = 1;
            }
        }
        if (run == CALIBRATE && calibrated[rate_index] < 5 &&
            trace.count >= SLICE_SECONDS * rate) {
            calibrate(&trace, path, reader, &paced[rate_index]);
            ++calibrated[rate_index];
        }
        if (run >= LEGACY_FAST &&
            (run <= FAST || replayed[rate_index] < MODE_TRACES_PER_RATE)) {
            enum replay_mode mode = run == LEGACY_FAST ? WALL_CLOCK : run == FAST ? AMPLITUDE :
                                    run == REPLAY_PHASE ? PHASE : REQUIRE_PREDICTION;
            replay_trace(&trace, path, reader, mode, &fast);
            ++replayed[rate_index];
            samples += trace.count;
        }
        tracker_trace_free(&trace);
        if ((run == FAST || run == LEGACY_FAST) && traces % 50 == 0)
            printf("T4: checked %u of %d amplitude traces\n", traces, TRACE_COUNT);
    }
    fclose(list);
    close(reader);
    check(traces == TRACE_COUNT && rates[0] == 100 && rates[1] == 100, "trace total");
    if (run == PACED_DUTY) {
        check(duty_checked[0] && duty_checked[1], "eligible paced duty slice at each rate");
        return;
    }
    if (run == CALIBRATE) {
        check(calibrated[0] == 5 && calibrated[1] == 5, "five paced slices at each rate");
        report_replay("paced 25 samples per second", paced[0]);
        report_replay("paced 66 samples per second", paced[1]);
        paced[0].inside += paced[1].inside;
        paced[0].open_inside += paced[1].open_inside;
        report_replay("paced combined", paced[0]);
        return;
    }
    unsigned expected = run <= FAST ? TRACE_COUNT / 2 : MODE_TRACES_PER_RATE;
    check(replayed[0] == expected && replayed[1] == expected, "replay count at each rate");
    printf("T4: %u real traces, %" PRIu64 " samples\n", replayed[0] + replayed[1], samples);
    report_replay(run <= FAST ? "fast amplitude" : run == REPLAY_PHASE ? "fast phase" :
                  "fast required prediction", fast);
    check(fast.inside > 0 && fast.open_inside > 0, "trace replay never showed an open beam");
    /* Five 60 second slices at each real rate gave 1690/12871 (13.13%).
       Allow for differences between the paced subset and the full list. */
    if (run <= FAST)
        check(fast.open_inside * 100 >= fast.inside * 10,
              "fast amplitude opened fewer than 10 percent of in window steps");
}

static const struct {
    const char *option;
    enum trace_run run;
} trace_options[] = {
    {"--paced", PACED_DUTY},
    {"--calibrate", CALIBRATE},
    {"--legacy-sweep", LEGACY_FAST},
    {"--sweep", FAST},
    {"--phase", REPLAY_PHASE},
    {"--require-prediction", REPLAY_PREDICTION}
};

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    check(argc == 2, "expected journal path or replay test");
    check(atexit(stop_gate) == 0, "prepare gate cleanup");
    if (!strcmp(argv[1], "reader") || !strcmp(argv[1], "test-reader")) {
        check_reader(!strcmp(argv[1], "test-reader"));
        return EXIT_SUCCESS;
    }
    if (!strcmp(argv[1], "--clock-check")) {
        check(setenv("BG_JOURNAL", "/dev/null", 1) == 0, "prepare fresh gate runs");
        check_replay_clock();
        return EXIT_SUCCESS;
    }
    for (size_t i = 0; i < sizeof(trace_options) / sizeof(trace_options[0]); ++i) {
        if (!strcmp(argv[1], trace_options[i].option)) {
            check(setenv("BG_JOURNAL", "/dev/null", 1) == 0, "prepare fresh gate runs");
            check_traces(trace_options[i].run);
            return EXIT_SUCCESS;
        }
    }
    gate = name_open(BG_GATE_NAME, 0);
    check(gate >= 0, "open gate");
    check_requests(argv[1]);
    return EXIT_SUCCESS;
}
