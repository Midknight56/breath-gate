#include "beam_status.h"
#include "bg_msgs.h"
#include "t4_clock.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MS UINT64_C(1000000)
#define JOURNAL "/tmp/t5-journal.csv"
#define BEAM_JOURNAL "/tmp/t5-beam-journal.csv"

enum { STALE_TRIALS = 10000 };

static const char *test;
static unsigned trial;
static pid_t gate_pid;
static int coid;
static int beam;
static FILE *journal;
static uint32_t sequence;
static uint64_t last_row_time;

static void check(bool pass, const char *detail)
{
    if (!pass) {
        fprintf(stderr, "T5 FAIL %s, trial %u: %s\n", test, trial, detail);
        exit(EXIT_FAILURE);
    }
}

static uint64_t now_ns(void)
{
    struct timespec time;
    check(clock_gettime(CLOCK_MONOTONIC, &time) == 0, "read the test clock");
    return (uint64_t)time.tv_sec * 1000 * MS + time.tv_nsec;
}

static void until(uint64_t time)
{
    struct timespec deadline = {.tv_sec = time / (1000 * MS),
                                .tv_nsec = time % (1000 * MS)};
    int result;
    do {
        result = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, NULL);
    } while (result == EINTR);
    check(result == 0, "wait for the next test checkpoint");
}

static void start_gate(bool replay)
{
    check(unlink(JOURNAL) == 0 || errno == ENOENT, "clear the test journal");
    last_row_time = 0;
    gate_pid = fork();
    check(gate_pid >= 0, "launch the controller");
    if (gate_pid == 0) {
        if (setenv("BG_JOURNAL", JOURNAL, 1) == 0) {
            if (replay)
                execl("/tmp/gate-core-test", "gate-core-test", "--test-clock", (char *)NULL);
            else
                execl("/tmp/gate-core", "gate-core", (char *)NULL);
        }
        _exit(127);
    }
    for (unsigned i = 0; i < 500; ++i) {
        coid = name_open(BG_GATE_NAME, 0);
        if (coid != -1)
            break;
        check(waitpid(gate_pid, NULL, WNOHANG) == 0, "controller exited before it was ready");
        until(now_ns() + 10 * MS);
    }
    check(coid != -1, "find the controller");
    journal = fopen(JOURNAL, "r");
    check(journal != NULL, "open the product journal");
}

static void kill_gate(void)
{
    int status;
    check(kill(gate_pid, SIGKILL) == 0, "kill the controller");
    check(waitpid(gate_pid, &status, 0) == gate_pid &&
          WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL, "confirm the controller was killed");
    name_close(coid);
}

static void send_sample(uint64_t capture, double position)
{
    bg_sample_t sample = {
        .header = {BG_MSG_SAMPLE, BG_WIRE_VERSION, 0},
        .sequence = ++sequence, .quality = BG_QUALITY_GOOD,
        .capture_ns = capture, .value_mm = position
    };
    check(MsgSend(coid, &sample, sizeof(sample), NULL, 0) == 0, "send a sample");
}

static void advance(uint64_t time)
{
    t4_clock_t request = {{T4_MSG_ADVANCE_CLOCK, BG_WIRE_VERSION, 0}, time};
    check(MsgSend(coid, &request, sizeof(request), NULL, 0) == 0, "advance the replay clock");
}

static bg_state_t state(bool on, uint32_t reason)
{
    bg_header_t request = {BG_MSG_STATE, BG_WIRE_VERSION, 0};
    bg_state_t reply;
    check(MsgSend(coid, &request, sizeof(request), &reply, sizeof(reply)) == 0, "read controller state");
    check(reply.beam_on == on && reply.hold_reason == reason, "unexpected controller state or hold reason");
    return reply;
}

static beam_status_t output(bool on)
{
    beam_status_t status;
    check(devctl(beam, BEAM_DCMD_STATUS, &status, sizeof(status), NULL) == EOK, "read output status");
    check(status.enabled == on, on ? "output status did not show ON" : "output status did not show OFF");
    int reader = open(BG_BEAM_PATH, O_RDONLY);
    check(reader != -1, "open the output");
    char text[5] = {0};
    ssize_t size = read(reader, text, sizeof(text));
    close(reader);
    const char *expected = on ? "ON\n" : "OFF\n";
    check(size == (ssize_t)strlen(expected) && strcmp(text, expected) == 0, "unexpected public output");
    return status;
}

static uint64_t row(bool on, uint32_t reason, const char *missing)
{
    char line[96];
    uint64_t time;
    unsigned actual_on, actual_reason;
    clearerr(journal);
    check(fgets(line, sizeof(line), journal) != NULL, missing);
    check(sscanf(line, "%" SCNu64 ",%u,%u", &time, &actual_on, &actual_reason) == 3,
          "invalid journal row");
    check(time >= last_row_time && actual_on == on && actual_reason == reason,
          "unexpected journal state or hold reason");
    last_row_time = time;
    return time;
}

static void replay_stale(void)
{
    test = "old input";
    start_gate(true);
    for (trial = 1; trial <= STALE_TRIALS; ++trial) {
        uint64_t capture = (uint64_t)trial * 220 * MS;
        send_sample(capture, 0);
        output(true);
        row(true, BG_HOLD_NONE, "fresh grant missing from the journal");
        advance(capture + 101 * MS);
        output(false);
        row(false, BG_HOLD_STALE_SAMPLE, "stale hold missing from the journal");
        send_sample(capture, 0);
        output(false);
        check(state(false, BG_HOLD_STALE_SAMPLE).counters.permits == trial,
              "a permit was granted after the input became old");
    }
    kill_gate();
    fclose(journal);
    printf("T5 PASS: 0 observed openings with old input in %u replay trials\n", STALE_TRIALS);
}

static void live_freeze(void)
{
    test = "sensor freeze";
    trial = 1;
    start_gate(false);
    uint64_t capture = now_ns();
    send_sample(capture, 0);
    output(true);
    row(true, BG_HOLD_NONE, "fresh grant missing from the journal");
    until(capture + 140 * MS);
    output(false);
    row(false, BG_HOLD_STALE_SAMPLE, "freeze hold missing from the journal");
    state(false, BG_HOLD_STALE_SAMPLE);
    kill_gate();
    fclose(journal);
    puts("T5 PASS: sensor freeze held with the stale sample reason");
}

static void replay_cough_and_drift(void)
{
    test = "cough";
    start_gate(true);
    send_sample(1000 * MS, -3);
    output(true);
    row(true, BG_HOLD_NONE, "fresh grant missing from the journal");
    send_sample(1040 * MS, 3);
    output(false);
    row(false, BG_HOLD_COUGH_OR_JUMP, "cough hold missing from the journal");
    state(false, BG_HOLD_COUGH_OR_JUMP);
    kill_gate();
    fclose(journal);
    puts("T5 PASS: cough held while the sample was still in the window");

    test = "baseline drift";
    start_gate(true);
    send_sample(1000 * MS, 3);
    row(true, BG_HOLD_NONE, "fresh grant missing from the journal");
    send_sample(1040 * MS, 2);
    send_sample(1080 * MS, 3);
    for (unsigned i = 1; i <= 13; ++i)
        send_sample((1080 + 40 * i) * MS, 3 - i * 0.4);
    output(true);
    send_sample(1640 * MS, -2);
    output(false);
    row(false, BG_HOLD_BASELINE_DRIFT, "drift hold missing from the journal");
    state(false, BG_HOLD_BASELINE_DRIFT);
    kill_gate();
    fclose(journal);
    puts("T5 PASS: baseline drift held while the sample was still in the window");
}

static void process_loss(void)
{
    test = "controller process loss";
    start_gate(false);
    uint64_t capture = now_ns();
    send_sample(capture, 0);
    output(true);
    row(true, BG_HOLD_NONE, "fresh grant missing from the journal");
    fclose(journal);
    kill_gate();
    check(now_ns() < capture + 100 * MS, "controller died after the input was already old");
    until(capture + 140 * MS);
    beam_status_t off = output(false);
    puts("T5 PASS: output closed after controller process loss");
    journal = fopen(BEAM_JOURNAL, "r");
    check(journal != NULL, "process loss hold missing from the beam journal");
    check(row(false, BG_HOLD_PROCESS_LOST, "process loss hold missing from the beam journal")
          == off.expired_ns, "beam journal time differs from the output transition");
    check(fgetc(journal) == EOF && feof(journal), "expected exactly one beam journal row");
    fclose(journal);
    puts("T5 PASS: journal recorded the process loss reason");
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    test = "setup";
    beam = open(BG_BEAM_PATH, O_RDONLY);
    check(beam != -1, "open the output status");
    trial = 1;
    process_loss();
    live_freeze();
    replay_cough_and_drift();
    replay_stale();
    close(beam);
    return EXIT_SUCCESS;
}
