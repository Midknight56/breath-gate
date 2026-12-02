#include "bg_msgs.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/dispatch.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>
#include <unistd.h>

static int handle_sample(int beam, const bg_sample_t *sample, uint64_t number)
{
    if (sample->header.version != BG_WIRE_VERSION || sample->header.reserved)
        return EINVAL;

    int in_window = sample->value_mm >= -3.0 && sample->value_mm <= 3.0;
    uint32_t reason = BG_HOLD_NONE;
    if (sample->quality != BG_QUALITY_GOOD)
        reason = BG_HOLD_STALE_SAMPLE;
    else if (!in_window)
        reason = BG_HOLD_OUT_OF_WINDOW;
    bg_permit_t permit = {
        .number = number, .valid_ms = reason == BG_HOLD_NONE ? BG_PERMIT_MAX_MS : 0,
        .reason = reason
    };
    return devctl(beam, BG_DCMD_PERMIT, &permit, sizeof(permit), NULL);
}

int main(void)
{
    int beam = open(BG_BEAM_PATH, O_WRONLY);
    if (beam == -1) {
        perror("open beam");
        return 1;
    }
    name_attach_t *gate = name_attach(NULL, BG_GATE_NAME, 0);
    if (!gate) {
        perror("attach gate");
        close(beam);
        return 1;
    }

    uint64_t number = 0;
    for (;;) {
        union {
            struct _pulse pulse;
            bg_sample_t sample;
            uint16_t type;
        } message;
        struct _msg_info info;
        int rcvid = MsgReceive(gate->chid, &message, sizeof(message), &info);
        if (rcvid == -1) {
            if (errno == EINTR)
                continue;
            perror("receive at gate");
            break;
        }
        if (rcvid == 0) {
            if (message.pulse.code == _PULSE_CODE_DISCONNECT)
                ConnectDetach(message.pulse.scoid);
            continue;
        }

        int status = ENOSYS;
        if (info.msglen >= (int)sizeof(message.type)) {
            if (message.type == _IO_CONNECT)
                status = EOK;
            else if (message.type == BG_MSG_SAMPLE)
                status = info.srcmsglen == sizeof(bg_sample_t)
                       ? handle_sample(beam, &message.sample, ++number) : EMSGSIZE;
        }
        if (status == EOK)
            MsgReply(rcvid, EOK, NULL, 0);
        else
            MsgError(rcvid, status);
    }
    name_detach(gate, 0);
    close(beam);
    return 1;
}
