#include "predictor.h"

#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/iofunc.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>
#include <time.h>

#define NS_PER_MS UINT64_C(1000000)
#define NS_PER_SECOND UINT64_C(1000000000)

static bool read_model(const char *path, bg_predictor_t *predictor)
{
    FILE *file = fopen(path, "r");
    if (!file)
        return false;
    char version[32], extra;
    uint64_t delay, history;
    int fields = fscanf(file, "%31s %9" SCNu64 " %2" SCNu64 " %c",
                        version, &delay, &history, &extra);
    bool valid = fields == 3 && feof(file) && !ferror(file) &&
                 strcmp(version, "BG_PREDICTOR_0.1") == 0 && history >= 8 &&
                 history <= BG_PREDICTOR_MAX_HISTORY && delay > 0 && delay <= UINT32_MAX;
    fclose(file);
    return valid && bg_predictor_init(predictor, (unsigned)history, (uint32_t)delay);
}

static int lower_priority(void)
{
    struct sched_param params;
    int policy;
    pthread_t self = pthread_self();
    int status = pthread_getschedparam(self, &policy, &params);
    if (status)
        return status;
    int minimum = sched_get_priority_min(policy);
    if (minimum == -1)
        return errno;
    int priority = params.sched_priority - 5;
    return pthread_setschedprio(self, priority < minimum ? minimum : priority);
}

static uint64_t now_ns(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1)
        return 0;
    return (uint64_t)now.tv_sec * NS_PER_SECOND + now.tv_nsec;
}

static void send_prediction(int *gate, const bg_sample_t *sample, bg_prediction_t *prediction)
{
    uint64_t horizon = prediction->delay_ms * NS_PER_MS;
    if (*gate == -1) {
        *gate = name_open(BG_GATE_NAME, 0);
        if (*gate == -1)
            return;
    }
    uint64_t now = now_ns();
    if (!now || sample->capture_ns > now || now - sample->capture_ns >= horizon ||
        sample->capture_ns > UINT64_MAX - horizon)
        return;
    prediction->made_ns = now;
    uint64_t deadline = sample->capture_ns + horizon;
    if (TimerTimeout(CLOCK_MONOTONIC, TIMER_ABSTIME | _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY,
                     NULL, &deadline, NULL) == -1)
        return;
    if (MsgSend(*gate, prediction, sizeof(*prediction), NULL, 0) == -1) {
        name_close(*gate);
        *gate = -1;
    }
}

static int receive_samples(int channel, bg_predictor_t *predictor)
{
    int gate = -1;
    int stream = -1;
    for (;;) {
        union {
            struct _pulse pulse;
            bg_sample_t sample;
            uint16_t type;
        } msg;
        struct _msg_info info;
        int rcvid = MsgReceive(channel, &msg, sizeof(msg), &info);
        if (rcvid == -1) {
            if (errno == EINTR)
                continue;
            perror("receive predictor sample");
            break;
        }
        if (rcvid == 0) {
            if (msg.pulse.code == _PULSE_CODE_DISCONNECT) {
                if (msg.pulse.scoid == stream) {
                    predictor->count = 0;
                    stream = -1;
                }
                ConnectDetach(msg.pulse.scoid);
            }
            continue;
        }
        if (info.msglen >= (int)sizeof(msg.type) && msg.type == _IO_CONNECT) {
            MsgReply(rcvid, 0, NULL, 0);
            continue;
        }
        if (info.msglen != sizeof(bg_sample_t) || info.srcmsglen != sizeof(bg_sample_t) ||
            msg.type != BG_MSG_SAMPLE) {
            MsgError(rcvid, EINVAL);
            continue;
        }
        if (stream != -1 && stream != info.scoid) {
            MsgError(rcvid, EBUSY);
            continue;
        }
        stream = info.scoid;
        if (MsgReply(rcvid, 0, NULL, 0) == -1)
            continue;
        bg_prediction_t prediction;
        uint64_t now = now_ns();
        if (now && bg_predictor_sample(predictor, &msg.sample, now, &prediction))
            send_prediction(&gate, &msg.sample, &prediction);
    }
    if (gate != -1)
        name_close(gate);
    return 1;
}

int main(int argc, char **argv)
{
    bg_predictor_t predictor;
    if (argc != 2 || !read_model(argv[1], &predictor)) {
        fprintf(stderr, "Usage: breath-predictor model_file (expected a valid 0.1 model)\n");
        return 2;
    }
    int status = lower_priority();
    if (status) {
        fprintf(stderr, "Set predictor priority: %s\n", strerror(status));
        return 1;
    }
    int channel = ChannelCreate(_NTO_CHF_FIXED_PRIORITY | _NTO_CHF_DISCONNECT);
    if (channel == -1) {
        perror("create predictor channel");
        return 1;
    }
    dispatch_t *dispatch = dispatch_create_channel(channel, 0);
    if (!dispatch) {
        perror("create predictor dispatch");
        ChannelDestroy(channel);
        return 1;
    }
    name_attach_t *name = name_attach(dispatch, BG_PREDICTOR_NAME, 0);
    if (!name) {
        perror("attach predictor name");
        dispatch_destroy(dispatch);
        return 1;
    }
    int result = receive_samples(name->chid, &predictor);
    name_detach(name, NAME_FLAG_DETACH_SAVEDPP);
    dispatch_destroy(dispatch);
    return result;
}
