#include "beam_status.h"
#include "bg_msgs.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/neutrino.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum {
    TRIALS = 1000, LOAD_TRIALS = 200, PERMIT_MS = 40, TIMER_STEP_MS = 1,
    SHARED_PC_MARGIN_MS = 50,
    /* The absolute timer can round up one clock tick. Budget 50 ms for guest
     * scheduling on the shared PC, within the project's 100 ms timing budget. */
    BOUND_MS = PERMIT_MS + TIMER_STEP_MS + SHARED_PC_MARGIN_MS,
    LOAD_WINDOW_MS = 2 * BOUND_MS,
    NS_PER_MS = 1000000
};
static const char *journal_path = "/tmp/t3-beam-journal.csv";
static const char timing_scope[] =
    "These are timings of our own program under QEMU on a shared PC, not a measure of QNX.";

typedef struct {
    unsigned on_time;
    unsigned late;
    unsigned still_open;
} load_counts_t;

/* Close time after grant, in ns, for every recorded close; split by how the sender was lost.
 * A killed sender closes the permit at once; a stopped sender's permit closes on its 40 ms timer. */
static uint64_t close_ns[2][TRIALS];
static unsigned close_count[2];

static int compare_u64(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

static void print_spread(const char *label)
{
    static const char *kind[2] = {"killed sender", "stopped sender (40 ms timer)"};
    for (int k = 0; k < 2; k++) {
        unsigned n = close_count[k];
        if (n == 0)
            continue;
        qsort(close_ns[k], n, sizeof(close_ns[k][0]), compare_u64);
        uint64_t median = close_ns[k][(n - 1) / 2];
        uint64_t p99 = close_ns[k][(n * 99 + 99) / 100 - 1];
        uint64_t max = close_ns[k][n - 1];
        printf("%s close time after grant, %s, %u closes: median %.3f ms, 99th percentile %.3f ms, "
               "max %.3f ms (bound %d ms is a ceiling, not a target)\n",
               label, kind[k], n, (double)median / NS_PER_MS, (double)p99 / NS_PER_MS,
               (double)max / NS_PER_MS, BOUND_MS);
    }
    close_count[0] = close_count[1] = 0;
}

static void require(int ok, const char *check)
{
    if (!ok) {
        fprintf(stderr, "T3: %s\n", check);
        exit(EXIT_FAILURE);
    }
}

static uint64_t now_ns(void)
{
    struct timespec now;
    require(clock_gettime(CLOCK_MONOTONIC, &now) == 0, "read test clock");
    return (uint64_t)now.tv_sec * 1000000000u + now.tv_nsec;
}

static void wait_until(uint64_t ns)
{
    struct timespec deadline = {
        .tv_sec = ns / 1000000000u, .tv_nsec = ns % 1000000000u
    };
    int status;
    do {
        status = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, NULL);
    } while (status == EINTR);
    require(status == 0, "wait for permit bound");
}

static int open_beam(int flags)
{
    int fd = open(BG_BEAM_PATH, flags);
    require(fd >= 0, "open simulated output");
    return fd;
}

static int output_is(const char *expected)
{
    int fd = open_beam(O_RDONLY);
    char text[5];
    ssize_t count = read(fd, text, sizeof(text));
    close(fd);
    return count == (ssize_t)strlen(expected) && !memcmp(text, expected, count);
}

static int permit(int fd, uint64_t number, uint32_t ms, uint32_t reason)
{
    bg_permit_t grant = {.number = number, .valid_ms = ms, .reason = reason};
    return devctl(fd, BG_DCMD_PERMIT, &grant, sizeof(grant), NULL);
}

static beam_status_t output_status(int fd)
{
    beam_status_t state = {0};
    int status = devctl(fd, BEAM_DCMD_STATUS, &state, sizeof(state), NULL);
    if (status != EOK) {
        fprintf(stderr, "T3: no independent output record (status %d)\n", status);
        exit(EXIT_FAILURE);
    }
    return state;
}

static void check_reader(void)
{
    struct passwd *writer = getpwnam("qnxuser");
    require(writer != NULL, "find permit writer account");
    uid_t writer_uid = writer->pw_uid;
    struct passwd *reader = getpwnam("nobody");
    uid_t uid = reader ? reader->pw_uid : 65534;
    gid_t gid = reader ? reader->pw_gid : 65534;
    require(uid != 0 && uid != writer_uid, "choose unprivileged reader identity");
    require(setgroups(0, NULL) == 0 && setgid(gid) == 0 && setuid(uid) == 0 &&
            geteuid() == uid, "drop to reader identity");
    require(output_is("OFF\n"), "reader can see OFF");
    int fd = open(BG_BEAM_PATH, O_WRONLY);
    require(fd == -1 && errno == EACCES, "reader was denied write open");
    fd = open_beam(O_RDONLY);
    require(permit(fd, 0, PERMIT_MS, BG_HOLD_NONE) == EBADF,
            "reader was denied permit");
    close(fd);
    puts("T3: reader sees OFF and cannot grant permits");
}

static void check_requests(void)
{
    require(output_is("OFF\n"), "startup must be OFF");
    int fd = open_beam(O_WRONLY);
    require(permit(fd, 1, BG_PERMIT_MAX_MS, BG_HOLD_NONE) == EOK &&
            output_is("ON\n"), "grant must turn output ON");
    require(permit(fd, 2, 0, BG_HOLD_OPERATOR) == EOK &&
            output_is("OFF\n"), "zero duration must turn output OFF");
    bg_permit_t grant = {.valid_ms = PERMIT_MS};
    require(devctl(fd, BG_DCMD_PERMIT, &grant, sizeof(grant) - 1, NULL) == EMSGSIZE,
            "short permit must be rejected");
    require(permit(fd, 3, BG_PERMIT_MAX_MS + 1, BG_HOLD_NONE) == EINVAL,
            "excess lifetime must be rejected");
    require(permit(fd, 3, PERMIT_MS, BG_HOLD_OPERATOR) == EINVAL,
            "positive permit with hold reason must be rejected");
    require(permit(fd, 3, 0, BG_HOLD_OPERATOR + 1) == EINVAL,
            "unknown hold reason must be rejected");
    require(output_is("OFF\n"), "invalid requests must leave output OFF");
    close(fd);
    puts("T3: startup, zero lifetime and invalid requests pass");
}

static pid_t start_sender(int reader, uint64_t number)
{
    int ready[2];
    require(pipe(ready) == 0, "make sender handshake");
    pid_t sender = fork();
    require(sender >= 0, "start permit sender");
    if (sender == 0) {
        close(reader);
        close(ready[0]);
        int fd = open_beam(O_WRONLY);
        require(permit(fd, number, PERMIT_MS, BG_HOLD_NONE) == EOK,
                "sender could not grant permit");
        require(write(ready[1], "1", 1) == 1, "signal grant");
        close(ready[1]);
        for (;;)
            pause();
    }
    close(ready[1]);
    char granted;
    ssize_t bytes = read(ready[0], &granted, 1);
    close(ready[0]);
    require(bytes == 1, "sender did not grant permit");
    return sender;
}

static void reap_sender(pid_t sender)
{
    int status;
    require(kill(sender, SIGKILL) == 0 &&
            waitpid(sender, &status, 0) == sender &&
            WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL,
            "confirm sender was killed");
}

static void check_row(FILE *journal, uint64_t expected_time)
{
    char expected[96], actual[96];
    snprintf(expected, sizeof(expected), "%" PRIu64 ",0,%u\n",
             expected_time, (unsigned)BG_HOLD_PROCESS_LOST);
    clearerr(journal);
    require(fgets(actual, sizeof(actual), journal) && strcmp(actual, expected) == 0,
            "beam journal must record the off time and process loss reason");
    require(fgetc(journal) == EOF && feof(journal),
            "beam journal must record exactly one row per loss of permit");
}

static void check_handles(FILE *journal)
{
    int previous = open_beam(O_WRONLY);
    int holder = open_beam(O_WRONLY);
    int duplicate = dup(holder);
    int reader = open_beam(O_RDONLY);
    require(duplicate >= 0, "duplicate the permit holder handle");
    require(permit(previous, 3, BG_PERMIT_MAX_MS, BG_HOLD_NONE) == EOK &&
            permit(holder, 4, BG_PERMIT_MAX_MS, BG_HOLD_NONE) == EOK,
            "replace the permit holder");
    require(close(previous) == 0 && close(holder) == 0 && output_is("ON\n"),
            "former holder and duplicate close must leave the active permit on");
    require(close(duplicate) == 0 && output_is("OFF\n"),
            "final holder close must turn output off before expiry");
    beam_status_t off = output_status(reader);
    require(!off.enabled && off.number == 4 && off.expired_ns >= off.granted_ns &&
            off.expired_ns < off.granted_ns + BG_PERMIT_MAX_MS * NS_PER_MS,
            "holder close must record the transition before expiry");
    check_row(journal, off.expired_ns);
    close(reader);
    puts("T3: only final holder close revoked the permit and wrote one row");
}

static load_counts_t check_losses(FILE *journal, int under_load)
{
    unsigned trials = under_load ? LOAD_TRIALS : TRIALS;
    load_counts_t counts = {0};
    int reader = open_beam(O_RDONLY);
    for (unsigned trial = 0; trial < trials; trial++) {
        uint64_t number = trial + 5;
        uint64_t before_ns = now_ns();
        pid_t sender = start_sender(reader, number);
        int was_on = output_is("ON\n");
        int stopped = trial % 2 != 0;
        int stop_status;
        uint64_t fault_ns = now_ns();
        if (stopped) {
            require(kill(sender, SIGSTOP) == 0 &&
                    waitpid(sender, &stop_status, WUNTRACED) == sender &&
                    WIFSTOPPED(stop_status) && WSTOPSIG(stop_status) == SIGSTOP,
                    "confirm sender was stopped");
        } else {
            reap_sender(sender);
        }
        uint64_t confirmed_ns = now_ns();
        wait_until(confirmed_ns + (under_load ? LOAD_WINDOW_MS : BOUND_MS) * NS_PER_MS);

        /* End the passive load window before sending anything that may wake
         * the old beam or closing the stopped sender's handle during cleanup. */
        uint64_t load_end_ns = under_load ? now_ns() : 0;
        int is_off = output_is("OFF\n");
        if (stopped)
            reap_sender(sender);
        require(was_on && is_off, "independent reader must see ON then OFF after sender loss");
        beam_status_t off = output_status(reader);
        uint64_t deadline_ns = off.granted_ns + PERMIT_MS * NS_PER_MS;
        if (off.enabled || off.number != number || off.granted_ns < before_ns ||
            fault_ns < off.granted_ns || fault_ns >= deadline_ns) {
            fprintf(stderr, "T3: trial %u did not start the fault during its permit\n", trial + 1);
            exit(EXIT_FAILURE);
        }
        require(off.expired_ns >= (stopped ? deadline_ns : fault_ns),
                "beam closed before the fault or stopped permit deadline");
        if (!under_load || off.expired_ns < load_end_ns)
            close_ns[stopped][close_count[stopped]++] = off.expired_ns - off.granted_ns;
        if (under_load) {
            if (off.expired_ns <= off.granted_ns + BOUND_MS * NS_PER_MS)
                ++counts.on_time;
            else if (off.expired_ns < load_end_ns)
                ++counts.late;
            else
                ++counts.still_open;
        } else if (off.expired_ns > off.granted_ns + BOUND_MS * NS_PER_MS) {
            fprintf(stderr, "T3: trial %u recorded its hold outside the expected bound "
                    "(closed %.3f ms after grant, bound %d ms)\n", trial + 1,
                    (double)(off.expired_ns - off.granted_ns) / NS_PER_MS, BOUND_MS);
            exit(EXIT_FAILURE);
        }
        check_row(journal, off.expired_ns);
    }
    close(reader);
    return counts;
}

static void check_timer_step(void)
{
    struct _clockperiod period;
    require(ClockPeriod(CLOCK_REALTIME, NULL, &period, 0) == 0 &&
            period.nsec > 0 && period.nsec <= TIMER_STEP_MS * NS_PER_MS,
            "guest clock tick exceeds the bound's 1 ms allowance");
}

static void check_load(FILE *journal, int control)
{
    const char *arm = control ? "T9 control" : "T9 shipped";
    check_timer_step();
    printf("T9: %s\n", timing_scope);
    load_counts_t counts = check_losses(journal, 1);
    printf("%s: %u/%u closed within %d ms of grant (%d ms lifetime), %u closed late, "
           "%u never closed while the load window ran\n",
           arm, counts.on_time, LOAD_TRIALS, BOUND_MS, PERMIT_MS, counts.late, counts.still_open);
    print_spread(arm);
    printf("%s: %u killed senders and %u stopped senders each recorded one row\n",
           arm, LOAD_TRIALS / 2, LOAD_TRIALS / 2);
    if (control) {
        require(counts.on_time > 0 && counts.on_time < LOAD_TRIALS,
                "T9 control must close some permits on time and miss others");
        puts("T9 control FAIL as expected");
    } else {
        require(counts.on_time == LOAD_TRIALS, "T9 shipped arm missed the close bound");
        puts("T9 shipped PASS");
    }
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "reader")) {
        check_reader();
        return EXIT_SUCCESS;
    }
    if (argc == 3 && (!strcmp(argv[1], "load") || !strcmp(argv[1], "load-control"))) {
        /* T9: permit losses only, while busy loops run (see src/beam/t9.sh). */
        journal_path = argv[2];
        FILE *journal = fopen(journal_path, "r");
        require(journal != NULL, "open the beam journal");
        check_load(journal, !strcmp(argv[1], "load-control"));
        fclose(journal);
        return EXIT_SUCCESS;
    }
    check_timer_step();
    puts(timing_scope);
    check_requests();
    FILE *journal = fopen(journal_path, "r");
    require(journal != NULL, "open the beam journal");
    check_handles(journal);
    check_losses(journal, 0);
    printf("T3: %u/%u permits closed within %d ms of grant (%d ms lifetime)\n",
           TRIALS, TRIALS, BOUND_MS, PERMIT_MS);
    print_spread("T3");
    printf("T3: %u killed senders and %u stopped senders each recorded one row\n",
           TRIALS / 2, TRIALS / 2);
    fclose(journal);
    return EXIT_SUCCESS;
}
