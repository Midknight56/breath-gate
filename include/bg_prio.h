#ifndef BG_PRIO_H
#define BG_PRIO_H

/* Set the calling thread to a fixed priority from bg_msgs.h. Returns 0 or an errno value. */
#include <pthread.h>
#include <sched.h>

static inline int bg_set_priority(int priority)
{
    struct sched_param param = {.sched_priority = priority};
    return pthread_setschedparam(pthread_self(), SCHED_FIFO, &param);
}

#endif
