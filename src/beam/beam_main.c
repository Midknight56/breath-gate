#include "bg_msgs.h"
#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/iofunc.h>
#include <sys/dispatch.h>
#include <sys/resmgr.h>
#include <time.h>

/* One dispatch thread owns the deadline. The simulated output is the
 * predicate now < expires_ns. No further message is needed for expiry. */
static uint64_t expires_ns;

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
    *now_ns = (uint64_t)now.tv_sec * 1000000000u + now.tv_nsec;
    return EOK;
}

static int beam_devctl(resmgr_context_t *ctp, io_devctl_t *msg, iofunc_ocb_t *ocb)
{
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
        expires_ns = 0;
        return status;
    }
    expires_ns = now_ns + (uint64_t)permit.valid_ms * 1000000u;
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
        strcpy(state, now_ns < expires_ns ? "ON\n" : "OFF\n");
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
    dispatch_context_t *context = dispatch_context_alloc(dispatch);
    if (!context) {
        perror("allocate beam context");
        return 1;
    }
    for (;;) {
        if (!dispatch_block(context)) {
            if (errno == EINTR)
                continue;
            perror("wait at beam");
            return 1;
        }
        dispatch_handler(context);
    }
}
