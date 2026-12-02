#include "beamprobe.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { TRIALS = 1000, WAIT_MS = 2000, RANDOM_MS = 30 };

static void die(const char *operation, int error)
{
    fprintf(stderr, "FAIL: %s: %s\n", operation, strerror(error));
    exit(EXIT_FAILURE);
}

static int64_t now_ns(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1)
        die("read check clock", errno);
    return (int64_t)now.tv_sec * 1000000000 + now.tv_nsec;
}

static void pause_ns(int64_t ns)
{
    struct timespec delay = { .tv_sec = 0, .tv_nsec = ns };
    while (nanosleep(&delay, &delay) == -1) {
        if (errno != EINTR)
            die("wait in check", errno);
    }
}

static uint32_t next_random(uint32_t *state)
{
    uint32_t value = *state;
    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;
    return *state = value;
}

static struct beam_state read_state(int fd)
{
    struct beam_state state = { 0 };
    int error = devctl(fd, BEAM_STATE, &state, sizeof(state), NULL);
    if (error != EOK)
        die("read probe state", error);
    return state;
}

static struct beam_state wait_state(int fd, int enabled, uint64_t after)
{
    int64_t until = now_ns() + WAIT_MS * NS_PER_MS;
    struct beam_state state;
    do {
        state = read_state(fd);
        uint64_t permit = enabled ? state.permits : state.expired_permit;
        if (state.enabled == (uint32_t)enabled && permit > after)
            return state;
        pause_ns(NS_PER_MS);
    } while (now_ns() < until);
    return state;
}

static void kill_sender(pid_t sender)
{
    if (kill(sender, SIGKILL) == -1)
        die("kill permit sender", errno);

    int status;
    while (waitpid(sender, &status, 0) == -1) {
        if (errno != EINTR)
            die("reap permit sender", errno);
    }
    if (!WIFSIGNALED(status) || WTERMSIG(status) != SIGKILL)
        die("sender did not exit from SIGKILL", EIO);
}

int main(void)
{
    int fd = open(BEAM_DEVICE, O_RDONLY | O_CLOEXEC);
    if (fd == -1)
        die("open " BEAM_DEVICE, errno);

    struct beam_state state = read_state(fd);
    if (state.enabled || state.permits || state.expired_permit)
        die("expected a fresh probe with enable OFF", EBUSY);

    uint32_t seed = (uint32_t)now_ns() ^ (uint32_t)getpid();
    if (!seed)
        seed = 1;
    uint32_t random = seed;
    unsigned off = 0;
    unsigned within = 0;
    int64_t largest = 0;
    int64_t total = 0;

    for (unsigned trial = 1; trial <= TRIALS; trial++) {
        uint64_t before = state.permits;
        pid_t sender = fork();
        if (sender == -1)
            die("start sender", errno);
        if (sender == 0) {
            execl("./sender", "./sender", (char *)NULL);
            die("exec ./sender", errno);
        }

        struct beam_state on = wait_state(fd, 1, before);
        if (!on.enabled || on.permits <= before) {
            kill_sender(sender);
            die("enable did not turn ON", ETIMEDOUT);
        }

        pause_ns(next_random(&random) % (RANDOM_MS * NS_PER_MS));
        int64_t kill_ns = now_ns();
        kill_sender(sender);
        state = wait_state(fd, 0, before);

        if (state.enabled || state.expired_permit != state.permits ||
            state.expired_permit < on.permits || state.off_ns < kill_ns) {
            fprintf(stderr, "FAIL: trial %u did not show a fresh OFF after sender kill\n", trial);
            if (state.enabled)
                break;
            continue;
        }

        int64_t elapsed = state.off_ns - state.last_permit_ns;
        off++;
        total += elapsed;
        if (elapsed > largest)
            largest = elapsed;
        if (elapsed >= PERMIT_MS * NS_PER_MS && elapsed <= (PERMIT_MS + TIMER_MS) * NS_PER_MS) {
            within++;
        } else {
            fprintf(stderr, "FAIL: trial %u our permit to OFF was %.6f ms\n",
                    trial, (double)elapsed / NS_PER_MS);
        }
    }

    printf("Seed: %" PRIu32 "\n", seed);
    printf("OFF after sender kill: %u/%u\n", off, TRIALS);
    printf("Within %d ms bound (%d ms permit + %d ms timer period): %u/%u\n",
           PERMIT_MS + TIMER_MS, PERMIT_MS, TIMER_MS, within, TRIALS);
    if (off)
        printf("Our permit to OFF: largest %.6f ms, mean %.6f ms\n",
               (double)largest / NS_PER_MS, (double)total / off / NS_PER_MS);
    puts(within == TRIALS ? "PASS" : "FAIL");
    return within == TRIALS ? EXIT_SUCCESS : EXIT_FAILURE;
}
