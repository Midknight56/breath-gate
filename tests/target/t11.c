#include "beam_status.h"
#include "bg_msgs.h"
#include "bg_wait.h"
#include "trace.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <signal.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/neutrino.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

static const uint64_t ns_per_sec = UINT64_C(1000000000);
static const char trace_path[] = "/tmp/trace.txt";
static pid_t predictor;
static pid_t tracker;

static void require(bool ok, const char *what)
{
    if (!ok) {
        fprintf(stderr, "%s\n", what);
        exit(EXIT_FAILURE);
    }
}

static void cleanup(void)
{
    const pid_t children[] = {tracker, predictor};
    for (size_t i = 0; i < sizeof(children) / sizeof(children[0]); ++i) {
        if (children[i] > 0) {
            kill(children[i], SIGKILL);
            waitpid(children[i], NULL, 0);
        }
    }
}

static pid_t start(char *const args[])
{
    posix_spawn_file_actions_t file;
    pid_t child;
    require(posix_spawn_file_actions_init(&file) == 0, "Cannot set up child output");
    require(posix_spawn_file_actions_adddup2(&file, STDERR_FILENO, STDOUT_FILENO) == 0,
            "Cannot redirect child output");
    int error = posix_spawn(&child, args[0], &file, NULL, args, environ);
    posix_spawn_file_actions_destroy(&file);
    require(error == 0, "Cannot start child");
    return child;
}

static int reap(pid_t *child, int options)
{
    int status;
    pid_t result;
    do {
        result = waitpid(*child, &status, options);
    } while (result == -1 && errno == EINTR);
    require(result == *child, "Cannot collect child status");
    if (WIFEXITED(status) || WIFSIGNALED(status))
        *child = 0;
    return status;
}

static uint64_t now_ns(void)
{
    struct timespec now;
    require(clock_gettime(CLOCK_MONOTONIC, &now) == 0, "Cannot read clock");
    return (uint64_t)now.tv_sec * ns_per_sec + now.tv_nsec;
}

static void sleep_until(uint64_t time)
{
    struct timespec deadline = {.tv_sec = time / ns_per_sec, .tv_nsec = time % ns_per_sec};
    int error;
    do {
        error = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, NULL);
    } while (error == EINTR);
    require(error == 0, "Cannot wait on guest clock");
}

static bg_state_t state(int gate)
{
    const bg_header_t request = {BG_MSG_STATE, BG_WIRE_VERSION, 0};
    bg_state_t reply;
    require(MsgSend(gate, &request, sizeof(request), &reply, sizeof(reply)) == 0 &&
            reply.header.type == BG_MSG_STATE && reply.header.version == BG_WIRE_VERSION &&
            reply.mode == BG_MODE_AMPLITUDE && reply.low_mm == -3 && reply.high_mm == 3,
            "Cannot read the amplitude gate");
    return reply;
}

static unsigned output_enabled(int beam)
{
    beam_status_t status;
    require(devctl(beam, BEAM_DCMD_STATUS, &status, sizeof(status), NULL) == 0,
            "Cannot read beam output");
    return status.enabled;
}

static uint64_t wait_for_open(int gate, int beam, const tracker_trace_t *trace,
                              uint64_t earliest)
{
    uint64_t deadline = now_ns() + 10 * ns_per_sec;
    while (now_ns() < deadline) {
        bg_state_t reading = state(gate);
        // Start a fault with an active permit and more inside readings ahead.
        size_t next = reading.counters.samples;
        if (reading.beam_on && reading.last_capture_ns >= earliest &&
            next >= 50 && next + 50 < trace->count &&
            trace->values[next] >= reading.low_mm && trace->values[next] <= reading.high_mm &&
            output_enabled(beam))
            return reading.last_capture_ns;
        sleep_until(now_ns() + 2 * 1000000);
    }
    require(false, "No active permit before fault");
    return 0;
}

static void mark(const char *event, uint64_t time, int gate, int beam)
{
    bg_state_t reading = state(gate);
    printf("%s,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%u,%u\n",
           event, time, reading.counters.samples, reading.counters.predictions,
           reading.last_capture_ns, output_enabled(beam), reading.hold_reason);
    require(fflush(stdout) == 0, "Cannot write phase record");
}

int main(void)
{
    require(atexit(cleanup) == 0, "Cannot register child cleanup");
    FILE *input = fopen(trace_path, "r");
    tracker_trace_t trace;
    require(input && tracker_trace_read(input, &trace) == 0, "Cannot read replay trace");
    fclose(input);

    int gate = bg_name_open_wait(BG_GATE_NAME, BG_START_WAIT_MS);
    int beam = open(BG_BEAM_PATH, O_RDONLY);
    require(gate != -1 && beam != -1, "Cannot open gate and beam");
    mark("before", now_ns(), gate, beam);

    predictor = start((char *const[]){"/tmp/predictor", "/tmp/linear.model", NULL});
    int ready = bg_name_open_wait("breath-predictor", BG_START_WAIT_MS);
    require(ready != -1, "Predictor did not start");
    name_close(ready);
    tracker = start((char *const[]){"/tmp/tracker", "--trace", "/tmp/trace.txt", "--predictor", NULL});

    uint64_t stop_reading = wait_for_open(gate, beam, &trace, 0);
    uint64_t stopped = now_ns();
    require(kill(predictor, SIGSTOP) == 0, "Cannot stop predictor");
    int status = reap(&predictor, WUNTRACED);
    require(WIFSTOPPED(status) && WSTOPSIG(status) == SIGSTOP, "Predictor did not stop");
    mark("stopped", stopped, gate, beam);
    sleep_until(stop_reading + 4 * ns_per_sec);

    uint64_t resumed = now_ns();
    mark("resumed", resumed, gate, beam);
    require(kill(predictor, SIGCONT) == 0, "Cannot resume predictor");
    wait_for_open(gate, beam, &trace, resumed + 4 * ns_per_sec);

    uint64_t killed = now_ns();
    require(kill(predictor, SIGKILL) == 0, "Cannot kill predictor");
    status = reap(&predictor, 0);
    require(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL, "Predictor did not die");
    mark("killed", killed, gate, beam);

    status = reap(&tracker, 0);
    require(WIFEXITED(status) && WEXITSTATUS(status) == 0, "Tracker did not finish the replay");
    sleep_until(now_ns() + ns_per_sec / 2);
    mark("end", now_ns(), gate, beam);
    tracker_trace_free(&trace);
    close(beam);
    name_close(gate);
    return 0;
}
