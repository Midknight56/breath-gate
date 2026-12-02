#ifndef BG_WAIT_H
#define BG_WAIT_H

/* Open a device or a named service that another process may not have registered yet.
 * Try again every 10 ms while it is missing, up to timeout_ms. On a final miss, print
 * what was missing and how long we waited, and return -1. QNX only. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/dispatch.h>
#include <time.h>

#define BG_START_WAIT_MS 5000u

static inline int bg_wait_step(const char *what, unsigned *waited, unsigned timeout_ms)
{
    const struct timespec step = {0, 10 * 1000 * 1000};
    if (*waited >= timeout_ms) {
        fprintf(stderr, "%s did not appear within %u ms\n", what, timeout_ms);
        errno = ENOENT;
        return -1;
    }
    nanosleep(&step, NULL);
    *waited += 10;
    return 0;
}

static inline int bg_open_wait(const char *path, int flags, unsigned timeout_ms)
{
    for (unsigned waited = 0;;) {
        int fd = open(path, flags);
        if (fd >= 0 || errno != ENOENT || bg_wait_step(path, &waited, timeout_ms) < 0)
            return fd;
    }
}

static inline int bg_name_open_wait(const char *name, unsigned timeout_ms)
{
    for (unsigned waited = 0;;) {
        int coid = name_open(name, 0);
        if (coid != -1 || errno != ENOENT || bg_wait_step(name, &waited, timeout_ms) < 0)
            return coid;
    }
}

#endif
