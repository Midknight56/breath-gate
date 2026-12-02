#include "predictor.h"

#include <assert.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <sys/dispatch.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>
#include <time.h>

#define STEP_NS UINT64_C(15000000)
#define NS_PER_SECOND UINT64_C(1000000000)

static uint64_t now_ns(void)
{
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (uint64_t)now.tv_sec * NS_PER_SECOND + now.tv_nsec;
}

static void send_sample(int predictor, unsigned sequence, uint64_t capture, double mm)
{
    bg_sample_t sample = {
        .header = {BG_MSG_SAMPLE, BG_WIRE_VERSION, 0},
        .sequence = sequence, .quality = BG_QUALITY_GOOD, .capture_ns = capture,
        .value_mm = mm
    };
    assert(MsgSend(predictor, &sample, sizeof(sample), NULL, 0) == 0);
}

static uint64_t send_series(int predictor, unsigned first, unsigned count)
{
    uint64_t end = now_ns();
    for (unsigned i = 0; i < count; ++i)
        send_sample(predictor, first + i, end - (count - 1 - i) * STEP_NS, i * 0.15);
    return end;
}

static void *send_samples(void *arg)
{
    unsigned history = *(unsigned *)arg;
    int predictor = name_open(BG_PREDICTOR_NAME, 0);
    assert(predictor != -1);
    uint64_t end = send_series(predictor, 1, history);
    struct timespec wait = { .tv_nsec = 550000000 };
    while (nanosleep(&wait, &wait) == -1)
        assert(errno == EINTR);
    send_sample(predictor, history + 1, end + STEP_NS, history * 0.15);
    send_series(predictor, history + 2, history);
    name_close(predictor);
    return NULL;
}

int main(int argc, char **argv)
{
    unsigned history;
    assert(argc == 2 && sscanf(argv[1], "%u", &history) == 1 && history >= 8 && history <= 32);
    name_attach_t *gate = name_attach(NULL, BG_GATE_NAME, 0);
    assert(gate);
    pthread_t sender;
    assert(pthread_create(&sender, NULL, send_samples, &history) == 0);
    const unsigned expected[] = {history, 2 * history + 1};
    unsigned proposals = 0;
    while (proposals < sizeof(expected) / sizeof(expected[0])) {
        union {
            struct _pulse pulse;
            uint16_t type;
            bg_prediction_t prediction;
        } msg;
        struct _msg_info info;
        int rcvid = MsgReceive(gate->chid, &msg, sizeof(msg), &info);
        assert(rcvid >= 0);
        if (rcvid == 0) {
            if (msg.pulse.code == _PULSE_CODE_DISCONNECT)
                ConnectDetach(msg.pulse.scoid);
            continue;
        }
        if (msg.type == _IO_CONNECT) {
            MsgReply(rcvid, 0, NULL, 0);
            continue;
        }
        assert(info.srcmsglen == sizeof(bg_prediction_t));
        const bg_prediction_t *p = &msg.prediction;
        assert(p->header.type == BG_MSG_PREDICTION && p->header.version == BG_WIRE_VERSION);
        assert(!p->header.reserved && p->sequence == expected[proposals] && p->delay_ms == 480);
        assert(p->made_ns > 0 && p->made_ns <= now_ns());
        assert(fabs(p->predicted_mm - ((history - 1) * 0.15 + 4.8)) < 1e-9);
        ++proposals;
        assert(MsgReply(rcvid, 0, NULL, 0) == 0);
    }
    assert(pthread_join(sender, NULL) == 0);
    name_detach(gate, 0);
    puts("PASS: runner sent two matching proposals and skipped the late sample");
    return 0;
}
