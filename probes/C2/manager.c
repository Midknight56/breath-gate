#include "beamprobe.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/iofunc.h>
#include <sys/dispatch.h>
#include <time.h>

static struct beam_state state;

static void die(const char *operation)
{
    perror(operation);
    exit(EXIT_FAILURE);
}

static int64_t now_ns(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1)
        die("read probe clock");
    return (int64_t)now.tv_sec * 1000000000 + now.tv_nsec;
}

static int expire(message_context_t *context, int code, unsigned flags, void *data)
{
    (void)context;
    (void)code;
    (void)flags;
    (void)data;

    if (state.enabled) {
        int64_t now = now_ns();
        if (now - state.last_permit_ns >= PERMIT_MS * NS_PER_MS) {
            state.enabled = 0;
            state.expired_permit = state.permits;
            state.off_ns = now;
        }
    }
    return EOK;
}

static int beam_devctl(resmgr_context_t *context, io_devctl_t *message, iofunc_ocb_t *ocb)
{
    int status = iofunc_devctl_default(context, message, ocb);
    if (status != _RESMGR_DEFAULT)
        return status;

    size_t reply_size = 0;
    switch (message->i.dcmd) {
    case BEAM_PERMIT: {
        uint32_t duration;
        if (!(ocb->ioflag & _IO_FLAG_WR))
            return EBADF;
        if (message->i.nbytes != sizeof(duration))
            return EINVAL;
        if (resmgr_msgread(context, &duration, sizeof(duration), sizeof(message->i)) != sizeof(duration))
            return EINVAL;
        if (duration != PERMIT_MS)
            return EINVAL;

        state.last_permit_ns = now_ns();
        state.permits++;
        state.enabled = 1;
        break;
    }
    case BEAM_STATE:
        if (!(ocb->ioflag & _IO_FLAG_RD))
            return EBADF;
        if (message->i.nbytes != sizeof(state))
            return EINVAL;
        reply_size = sizeof(state);
        memcpy(_IO_OUTPUT_PAYLOAD(message), &state, reply_size);
        break;
    default:
        return ENOTTY;
    }

    memset(&message->o, 0, sizeof(message->o));
    message->o.nbytes = reply_size;
    return _RESMGR_PTR(context, &message->o, sizeof(message->o) + reply_size);
}

int main(void)
{
    dispatch_t *dispatch = dispatch_create();
    if (!dispatch)
        die("create probe dispatch");

    resmgr_connect_funcs_t connect;
    resmgr_io_funcs_t io;
    iofunc_attr_t attr;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect, _RESMGR_IO_NFUNCS, &io);
    io.devctl = beam_devctl;
    iofunc_attr_init(&attr, S_IFNAM | 0666, NULL, NULL);
    if (resmgr_attach(dispatch, NULL, BEAM_DEVICE, _FTYPE_ANY, 0, &connect, &io, &attr) == -1)
        die("register " BEAM_DEVICE);

    int code = pulse_attach(dispatch, MSG_FLAG_ALLOC_PULSE, 0, expire, NULL);
    if (code == -1)
        die("attach probe timer handler");
    int channel = message_connect(dispatch, MSG_FLAG_SIDE_CHANNEL);
    if (channel == -1)
        die("connect to probe channel");

    struct sigevent event;
    SIGEV_PULSE_INIT(&event, channel, SIGEV_PULSE_PRIO_INHERIT, code, 0);
    timer_t timer;
    if (timer_create(CLOCK_MONOTONIC, &event, &timer) == -1)
        die("create probe timer");

    struct itimerspec interval = {
        .it_value = { .tv_nsec = TIMER_MS * NS_PER_MS },
        .it_interval = { .tv_nsec = TIMER_MS * NS_PER_MS },
    };
    if (timer_settime(timer, 0, &interval, NULL) == -1)
        die("arm probe timer");

    dispatch_context_t *context = dispatch_context_alloc(dispatch);
    if (!context)
        die("allocate probe context");

    for (;;) {
        dispatch_context_t *received = dispatch_block(context);
        if (!received) {
            if (errno == EINTR)
                continue;
            die("wait for probe message");
        }
        dispatch_handler(received);
    }
}
