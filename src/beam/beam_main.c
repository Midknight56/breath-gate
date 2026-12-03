#include "beam_status.h"
#include "bg_msgs.h"
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pthread.h>
#include <pwd.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/iofunc.h>
#include <sys/dispatch.h>
#include <sys/resmgr.h>
#include <time.h>

enum { NS_PER_MS = 1000000, NS_PER_SEC = 1000000000 };

/* One dispatch thread owns the simulated output and its timer. */
static beam_status_t output;
static uint64_t expires_ns;
static timer_t expiry_timer;
static iofunc_ocb_t *permit_holder;
static FILE *journal;

typedef struct {
    iofunc_ocb_t base;
    char text[5];
} beam_reader_t;

static iofunc_ocb_t *new_reader(resmgr_context_t *ctp, iofunc_attr_t *attr)
{
    (void)ctp;
    (void)attr;
    return calloc(1, sizeof(beam_reader_t));
}

static void free_reader(iofunc_ocb_t *ocb)
{
    free(ocb);
}

static int beam_clock(uint64_t *now_ns)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1)
        return errno;
    *now_ns = (uint64_t)now.tv_sec * NS_PER_SEC + now.tv_nsec;
    return EOK;
}

static void beam_hold(uint64_t now_ns)
{
    output.enabled = 0;
    output.expired_ns = now_ns;
    permit_holder = NULL;
    /* Both close and expiry mean the source stopped providing a fresh permit. */
    if (fprintf(journal, "%" PRIu64 ",0,%u\n", now_ns,
                (unsigned)BG_HOLD_PROCESS_LOST) < 0 || fflush(journal) == EOF)
        perror("write beam journal");
}

static int beam_close(resmgr_context_t *ctp, void *reserved, iofunc_ocb_t *ocb)
{
    if (ocb == permit_holder) {
        uint64_t now_ns = output.granted_ns;
        beam_clock(&now_ns);
        beam_hold(now_ns);
    }
    return iofunc_close_ocb_default(ctp, reserved, ocb);
}

static int beam_expire(message_context_t *context, int code, unsigned flags, void *data)
{
    (void)context;
    (void)code;
    (void)flags;
    (void)data;

    uint64_t now_ns = output.granted_ns;
    /* A pulse queued before renewal cannot expire the new permit early. */
    if (output.enabled && (beam_clock(&now_ns) != EOK || now_ns >= expires_ns))
        beam_hold(now_ns);
    return EOK;
}

static int beam_init_timer(dispatch_t *dispatch)
{
    int pulse = pulse_attach(dispatch, MSG_FLAG_ALLOC_PULSE, 0, beam_expire, NULL);
    if (pulse == -1)
        return -1;
    int channel = message_connect(dispatch, MSG_FLAG_SIDE_CHANNEL);
    if (channel == -1)
        return -1;
    struct sigevent event;
    /* The expiry pulse runs at a fixed high priority so it never waits behind other work. */
    SIGEV_PULSE_INIT(&event, channel, BG_PRIO_BEAM, pulse, 0);
    return timer_create(CLOCK_MONOTONIC, &event, &expiry_timer);
}

static int beam_report(resmgr_context_t *ctp, io_devctl_t *msg, iofunc_ocb_t *ocb)
{
    if (!(ocb->ioflag & _IO_FLAG_RD))
        return EBADF;
    if (msg->i.nbytes != sizeof(output))
        return EMSGSIZE;
    memset(&msg->o, 0, sizeof(msg->o));
    msg->o.nbytes = sizeof(output);
    memcpy(_IO_OUTPUT_PAYLOAD(msg), &output, sizeof(output));
    return _RESMGR_PTR(ctp, &msg->o, sizeof(msg->o) + sizeof(output));
}

static int beam_devctl(resmgr_context_t *ctp, io_devctl_t *msg, iofunc_ocb_t *ocb)
{
    if (msg->i.dcmd == BEAM_DCMD_STATUS)
        return beam_report(ctp, msg, ocb);
    if (msg->i.dcmd != BG_DCMD_PERMIT)
        return iofunc_devctl_default(ctp, msg, ocb);
    if (!(ocb->ioflag & _IO_FLAG_WR))
        return EBADF;
    bg_permit_t permit;
    if (msg->i.nbytes != sizeof(permit) ||
        resmgr_msgread(ctp, &permit, sizeof(permit), sizeof(msg->i)) != sizeof(permit))
        return EMSGSIZE;
    if (permit.valid_ms > BG_PERMIT_MAX_MS || permit.reason > BG_HOLD_OPERATOR ||
        (permit.valid_ms && permit.reason != BG_HOLD_NONE))
        return EINVAL;

    uint64_t now_ns = 0;
    int status = beam_clock(&now_ns);
    if (status != EOK) {
        if (output.enabled)
            beam_hold(output.granted_ns);
        return status;
    }
    if (output.enabled && now_ns >= expires_ns)
        beam_hold(now_ns);

    uint64_t deadline_ns = permit.valid_ms ? now_ns + (uint64_t)permit.valid_ms * NS_PER_MS : 0;
    const struct itimerspec timer = {
        .it_value = {.tv_sec = deadline_ns / NS_PER_SEC, .tv_nsec = deadline_ns % NS_PER_SEC}
    };
    if (timer_settime(expiry_timer, TIMER_ABSTIME, &timer, NULL) == -1) {
        status = errno;
        output.enabled = 0;
        permit_holder = NULL;
        return status;
    }
    expires_ns = deadline_ns;
    permit_holder = permit.valid_ms ? ocb : NULL;
    output = (beam_status_t){
        .number = permit.number, .granted_ns = now_ns, .enabled = permit.valid_ms != 0
    };
    memset(&msg->o, 0, sizeof(msg->o));
    return _RESMGR_PTR(ctp, &msg->o, sizeof(msg->o));
}

static int beam_read(resmgr_context_t *ctp, io_read_t *msg, iofunc_ocb_t *ocb)
{
    int status = iofunc_read_verify(ctp, msg, ocb, NULL);
    if (status != EOK)
        return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE)
        return ENOSYS;

    char *state = ((beam_reader_t *)ocb)->text;
    if (ocb->offset == 0) {
        uint64_t now_ns = 0;
        status = beam_clock(&now_ns);
        if (status != EOK)
            return status;
        strcpy(state, output.enabled && now_ns < expires_ns ? "ON\n" : "OFF\n");
    }
    size_t size = strlen(state);
    size_t offset = (size_t)ocb->offset;
    size_t count = offset < size ? size - offset : 0;
    if (count > msg->i.nbytes)
        count = msg->i.nbytes;
    _IO_SET_READ_NBYTES(ctp, count);
    if (count == 0)
        return _RESMGR_NPARTS(0);
    ocb->offset += count;
    return _RESMGR_PTR(ctp, state + offset, count);
}

int main(void)
{
    struct sched_param param = {.sched_priority = BG_PRIO_BEAM};
    int sched_error = pthread_setschedparam(pthread_self(), SCHED_FIFO, &param);
    if (sched_error) {
        fprintf(stderr, "set beam priority: %s\n", strerror(sched_error));
        return 1;
    }
    const char *path = getenv("BG_BEAM_JOURNAL");
    journal = fopen(path ? path : "beam-journal.csv", "a");
    if (!journal) {
        perror("open beam journal");
        return 1;
    }
    dispatch_t *dispatch = dispatch_create();
    if (!dispatch) {
        perror("create beam dispatcher");
        return 1;
    }
    resmgr_connect_funcs_t connect;
    resmgr_io_funcs_t io;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect, _RESMGR_IO_NFUNCS, &io);
    io.devctl = beam_devctl;
    io.read = beam_read;
    io.close_ocb = beam_close;
    iofunc_attr_t attr;
    iofunc_attr_init(&attr, S_IFCHR | 0644, NULL, NULL);
    iofunc_funcs_t funcs = {
        .nfuncs = _IOFUNC_NFUNCS, .ocb_calloc = new_reader, .ocb_free = free_reader
    };
    iofunc_mount_t mount = {.funcs = &funcs};
    attr.mount = &mount;
    struct passwd *writer = getpwnam("qnxuser");
    if (!writer) {
        fprintf(stderr, "Missing quick start controller account\n");
        return 1;
    }
    attr.uid = writer->pw_uid;
    if (resmgr_attach(dispatch, NULL, BG_BEAM_PATH, _FTYPE_ANY, 0,
                      &connect, &io, &attr) == -1) {
        perror("attach beam");
        return 1;
    }
    if (beam_init_timer(dispatch) == -1) {
        perror("prepare beam expiry");
        return 1;
    }
    dispatch_context_t *context = dispatch_context_alloc(dispatch);
    if (!context) {
        perror("allocate beam context");
        return 1;
    }
    for (;;) {
        dispatch_context_t *received = dispatch_block(context);
        if (!received) {
            if (errno == EINTR)
                continue;
            perror("wait at beam");
            return 1;
        }
        dispatch_handler(received);
    }
}
