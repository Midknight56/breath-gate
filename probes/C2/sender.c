#include "beamprobe.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void die(const char *operation, int error)
{
    fprintf(stderr, "%s: %s\n", operation, strerror(error));
    exit(EXIT_FAILURE);
}

int main(void)
{
    int fd = open(BEAM_DEVICE, O_WRONLY);
    if (fd == -1)
        die("open " BEAM_DEVICE, errno);

    struct timespec next;
    if (clock_gettime(CLOCK_MONOTONIC, &next) == -1)
        die("read sender clock", errno);

    for (;;) {
        uint32_t duration = PERMIT_MS;
        int error = devctl(fd, BEAM_PERMIT, &duration, sizeof(duration), NULL);
        if (error != EOK)
            die("renew probe permit", error);

        next.tv_nsec += RENEW_MS * NS_PER_MS;
        if (next.tv_nsec >= 1000000000) {
            next.tv_sec++;
            next.tv_nsec -= 1000000000;
        }

        do {
            error = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
        } while (error == EINTR);
        if (error != EOK)
            die("wait for next renewal", error);
    }
}
