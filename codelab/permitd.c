#include "permit.h"

#include <errno.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/iofunc.h>
#include <sys/dispatch.h>
#include <sys/resmgr.h>
#include <time.h>

/* One dispatch thread owns the permit and both ways of clearing it. */
static iofunc_ocb_t *holder;
static struct timespec deadline;
static timer_t timer;

static void turn_off(const char *reason)
{
    if (!holder)
        return;
    holder = NULL;
    puts(reason);
}

static int check_deadline(struct timespec *now)
{
    if (clock_gettime(CLOCK_MONOTONIC, now) == -1) {
        int status = errno;
        turn_off("OFF clock error");
        return status;
    }
    if (now->tv_sec > deadline.tv_sec ||
        (now->tv_sec == deadline.tv_sec && now->tv_nsec >= deadline.tv_nsec))
        turn_off("OFF expired");
    return EOK;
}

static int on_pulse(message_context_t *ctp, int code, unsigned flags, void *data)
{
    (void)ctp;
    (void)code;
    (void)flags;
    (void)data;

    /* A pulse queued before renewal can arrive after renewal. */
    struct timespec now;
    if (holder)
        check_deadline(&now);
    return EOK;
}

static int on_close(resmgr_context_t *ctp, void *reserved, iofunc_ocb_t *ocb)
{
    if (holder == ocb) {
        struct timespec now;
        check_deadline(&now);
        turn_off("OFF client gone");
    }
    return iofunc_close_ocb_default(ctp, reserved, ocb);
}

static int renew(iofunc_ocb_t *ocb, struct timespec now)
{
    now.tv_sec += PERMIT_SECONDS;
    const struct itimerspec arm = {.it_value = now};
    if (timer_settime(timer, TIMER_ABSTIME, &arm, NULL) == -1) {
        int status = errno;
        turn_off("OFF timer error");
        return status;
    }
    deadline = arm.it_value;
    if (!holder)
        puts("ON renewed");
    holder = ocb;
    return EOK;
}

static int on_devctl(resmgr_context_t *ctp, io_devctl_t *msg, iofunc_ocb_t *ocb)
{
    int command = msg->i.dcmd;
    if (command == PERMIT_RENEW) {
        if (!(ocb->ioflag & _IO_FLAG_WR))
            return EBADF;
        if (msg->i.nbytes != 0)
            return EINVAL;
    } else if (command == PERMIT_STATUS) {
        if (!(ocb->ioflag & _IO_FLAG_RD))
            return EBADF;
        if (msg->i.nbytes != sizeof(int))
            return EINVAL;
    } else {
        return iofunc_devctl_default(ctp, msg, ocb);
    }

    struct timespec now;
    int status = check_deadline(&now);
    if (status == EOK && command == PERMIT_RENEW)
        status = renew(ocb, now);
    if (status != EOK)
        return status;

    memset(&msg->o, 0, sizeof(msg->o));
    if (command == PERMIT_STATUS) {
        int enabled = holder != NULL;
        msg->o.nbytes = sizeof(enabled);
        memcpy(_IO_OUTPUT_PAYLOAD(msg), &enabled, sizeof(enabled));
    }
    return _RESMGR_PTR(ctp, &msg->o, sizeof(msg->o) + msg->o.nbytes);
}

static int setup_timer(dispatch_t *dispatch)
{
    int pulse = pulse_attach(dispatch, MSG_FLAG_ALLOC_PULSE, 0, on_pulse, NULL);
    if (pulse == -1)
        return -1;
    int connection = message_connect(dispatch, MSG_FLAG_SIDE_CHANNEL);
    if (connection == -1)
        return -1;
    struct sigevent event;
    SIGEV_PULSE_INIT(&event, connection, SIGEV_PULSE_PRIO_INHERIT, pulse, 0);
    return timer_create(CLOCK_MONOTONIC, &event, &timer);
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    struct passwd *writer = getpwnam("qnxuser");
    if (!writer) {
        fputs("The lab needs the qnxuser account.\n", stderr);
        return 1;
    }
    uid_t writer_uid = writer->pw_uid;
    dispatch_t *dispatch = dispatch_create();
    if (!dispatch) {
        perror("prepare lab server");
        return 1;
    }

    resmgr_connect_funcs_t connect;
    resmgr_io_funcs_t io;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect, _RESMGR_IO_NFUNCS, &io);
    io.devctl = on_devctl;
    io.close_ocb = on_close;
    iofunc_attr_t attr;
    iofunc_attr_init(&attr, S_IFCHR | 0644, NULL, NULL);
    attr.uid = writer_uid;
    if (resmgr_attach(dispatch, NULL, PERMIT_PATH, _FTYPE_ANY, 0,
                      &connect, &io, &attr) == -1 || setup_timer(dispatch) == -1) {
        perror("prepare permit device");
        return 1;
    }

    dispatch_context_t *context = dispatch_context_alloc(dispatch);
    if (!context) {
        perror("prepare message loop");
        return 1;
    }
    for (;;) {
        dispatch_context_t *message = dispatch_block(context);
        if (message) {
            dispatch_handler(message);
        } else if (errno != EINTR) {
            perror("wait for a lab message");
            return 1;
        }
    }
}
