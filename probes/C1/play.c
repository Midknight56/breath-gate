#define _QNX_SOURCE
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/neutrino.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { NS_PER_SECOND = 1000000000, NS_PER_MS = 1000000 };

struct sample {
    uint64_t index;
    double mm;
    int end;
};

struct result {
    uint64_t received;
    uint64_t over_2ms;
    int64_t span_ns;
};

static int64_t nanoseconds(struct timespec time)
{
    return (int64_t)time.tv_sec * NS_PER_SECOND + time.tv_nsec;
}

static int receive_samples(int ready, int rate)
{
    int channel = ChannelCreate(0);
    if (channel == -1)
        perror("create receiver channel");
    if (write(ready, &channel, sizeof channel) != sizeof channel || channel == -1)
        return 1;
    close(ready);

    struct result result = {0};
    int64_t previous = 0;
    for (;;) {
        struct sample sample;
        struct _msg_info info;
        rcvid_t message = MsgReceive(channel, &sample, sizeof sample, &info);
        if (message < 0)
            return 1;
        if (message == 0)
            continue;
        struct timespec now;
        if (clock_gettime(CLOCK_MONOTONIC, &now) == -1)
            return 1;
        if (info.srcmsglen != sizeof sample || sample.index != result.received ||
            !isfinite(sample.mm)) {
            MsgError(message, EINVAL);
            return 1;
        }
        if (sample.end)
            return MsgReply(message, 0, &result, sizeof result) == -1;

        int64_t current = nanoseconds(now);
        if (result.received > 0) {
            int64_t interval = current - previous;
            result.span_ns += interval;
            if (llabs(interval * rate - NS_PER_SECOND) > 2LL * NS_PER_MS * rate)
                ++result.over_2ms;
        }
        previous = current;
        ++result.received;
        if (MsgReply(message, 0, NULL, 0) == -1)
            return 1;
    }
}

static int play(FILE *file, int connection, int rate, struct sample *sample,
                struct result *result)
{
    struct timespec start;
    if (clock_gettime(CLOCK_MONOTONIC, &start) == -1)
        return -1;

    char line[256];
    while (fgets(line, sizeof line, file)) {
        if (line[0] == '#')
            continue;
        char *end;
        errno = 0;
        sample->mm = strtod(line, &end);
        if (errno || end == line || !isfinite(sample->mm)) {
            errno = EINVAL;
            return -1;
        }
        while (isspace((unsigned char)*end))
            ++end;
        if (*end) {
            errno = EINVAL;
            return -1;
        }

        int64_t due = nanoseconds(start) + sample->index * NS_PER_SECOND / rate;
        struct timespec deadline = {due / NS_PER_SECOND, due % NS_PER_SECOND};
        int error;
        do {
            error = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, NULL);
        } while (error == EINTR);
        if (error) {
            errno = error;
            return -1;
        }
        if (MsgSend(connection, sample, sizeof *sample, NULL, 0) == -1)
            return -1;
        ++sample->index;
    }
    if (ferror(file))
        return -1;
    if (sample->index < 2) {
        errno = EINVAL;
        return -1;
    }
    sample->end = 1;
    return MsgSend(connection, sample, sizeof *sample, result, sizeof *result);
}

int main(int argc, char **argv)
{
    int rate = 0;
    if (argc == 3) {
        char *end;
        long parsed = strtol(argv[1], &end, 10);
        if (!*end && (parsed == 25 || parsed == 66))
            rate = (int)parsed;
    }
    if (!rate) {
        fprintf(stderr, "usage: %s {25|66} trace.txt\n", argv[0]);
        return 1;
    }
    FILE *file = fopen(argv[2], "r");
    if (!file) {
        perror("open trace");
        return 1;
    }
    int ready[2];
    if (pipe(ready) == -1) {
        perror("open receiver readiness pipe");
        return 1;
    }
    pid_t child = fork();
    if (child == -1) {
        perror("start receiver");
        return 1;
    }
    if (child == 0) {
        close(ready[0]);
        fclose(file);
        _exit(receive_samples(ready[1], rate));
    }
    close(ready[1]);
    int channel;
    ssize_t bytes = read(ready[0], &channel, sizeof channel);
    close(ready[0]);
    int connection = -1;
    if (bytes == sizeof channel && channel != -1)
        connection = ConnectAttach(ND_LOCAL_NODE, child, channel, _NTO_SIDE_CHANNEL, 0);

    struct sample sample = {0};
    struct result result = {0};
    int failed = 1;
    if (connection == -1) {
        fprintf(stderr, "could not connect to receiver\n");
    } else {
        failed = play(file, connection, rate, &sample, &result) == -1;
        if (failed)
            perror("play trace");
        ConnectDetach(connection);
    }
    fclose(file);
    if (failed)
        kill(child, SIGTERM);
    int status;
    if (waitpid(child, &status, 0) != child || !WIFEXITED(status) ||
        WEXITSTATUS(status) || failed || result.received != sample.index)
        return 1;

    uint64_t intervals = result.received - 1;
    printf("rate=%d sent=%" PRIu64 " received=%" PRIu64 " intervals=%" PRIu64
           " mean_ms=%.6f over_2ms=%" PRIu64 "\n", rate, sample.index,
           result.received, intervals, (double)result.span_ns / intervals / NS_PER_MS,
           result.over_2ms);
    return 0;
}
