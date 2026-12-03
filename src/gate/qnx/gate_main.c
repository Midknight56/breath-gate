#include "gate_core.h"
#include "bg_wait.h"
#include "beam_status.h"
#include "t4_clock.h"
#include "bg_prio.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>
#include <time.h>
#include <unistd.h>

#define NS_PER_MS UINT64_C(1000000)
#define NS_PER_SECOND UINT64_C(1000000000)
#define DUTY_SCALE 1000000u

enum { LEASE_MS = 100 };

static bg_gate_settings_t settings = {
    .mode = BG_MODE_AMPLITUDE, .low_mm = -3, .high_mm = 3,
    .phase_start_ppm = 0, .phase_end_ppm = 399999,
    .max_sample_age_ms = LEASE_MS, .max_prediction_age_ms = LEASE_MS,
    .max_jump_mm = 5, .max_baseline_drift_mm = 4,
    .min_breath_period_ms = 500, .max_breath_period_ms = 10000
};

typedef union {
    struct _pulse pulse;
    bg_header_t header;
    bg_sample_t sample;
    bg_prediction_t prediction;
    t4_clock_t clock;
} message_t;

typedef struct {
    bg_gate_t *core;
    FILE *journal;
    int beam;
    uint64_t now;
    uint64_t started;
    uint64_t on_since;
    uint64_t on_total;
    uint64_t lease_end;
    uint64_t number;
    uint64_t grants;
    uint32_t off_reason;
    bg_sample_t sample;
    bg_prediction_t prediction;
    bool test_clock;
    bool have_sample;
    bool have_prediction;
} controller_t;

static uint64_t gate_now(void *context)
{
    return ((const controller_t *)context)->now;
}

static int update_clock(controller_t *gate)
{
    if (gate->test_clock)
        return EOK;
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1)
        return errno;
    gate->now = (uint64_t)now.tv_sec * NS_PER_SECOND + now.tv_nsec;
    return EOK;
}

static uint64_t sample_end(const controller_t *gate)
{
    return gate->sample.capture_ns + settings.max_sample_age_ms * NS_PER_MS;
}

static uint64_t prediction_end(const controller_t *gate)
{
    uint64_t age = gate->prediction.made_ns + settings.max_prediction_age_ms * NS_PER_MS;
    uint64_t horizon = gate->sample.capture_ns + gate->prediction.delay_ms * NS_PER_MS;
    return age < horizon ? age : horizon;
}

static int transition(controller_t *gate, bool on, uint64_t time, uint32_t reason)
{
    if (on == (gate->lease_end != 0))
        return EOK;
    if (on) {
        gate->on_since = time;
    } else {
        gate->on_total += time - gate->on_since;
        gate->lease_end = 0;
        gate->off_reason = reason;
    }
    if (fprintf(gate->journal, "%" PRIu64 ",%u,%u\n", time, (unsigned)on, reason) < 0 ||
        fflush(gate->journal) == EOF)
        return errno ? errno : EIO;
    return EOK;
}

static int permit(controller_t *gate, uint32_t lifetime, uint32_t reason)
{
    bg_permit_t request = {++gate->number, lifetime, reason};
    int error = devctl(gate->beam, BG_DCMD_PERMIT, &request, sizeof(request), NULL);
    if (error != EOK)
        return error;

    beam_status_t observed;
    error = devctl(gate->beam, BEAM_DCMD_STATUS, &observed, sizeof(observed), NULL);
    if (error != EOK)
        return error;
    if (observed.number != request.number)
        return EIO;

    uint64_t granted = gate->test_clock ? gate->now : observed.granted_ns;
    if (gate->lease_end && granted >= gate->lease_end) {
        error = transition(gate, false, gate->lease_end, gate->off_reason);
        if (error != EOK)
            return error;
    }
    if (!lifetime)
        return transition(gate, false, granted, reason);

    ++gate->grants;
    error = transition(gate, true, granted, BG_HOLD_NONE);
    gate->lease_end = granted + lifetime * NS_PER_MS;
    return error;
}

static int apply_decision(controller_t *gate, bool renew)
{
    bg_decision_t decision = bg_gate_decision(gate->core);
    if (gate->lease_end && gate->now >= gate->lease_end) {
        int error = gate->test_clock ? permit(gate, 0, gate->off_reason) :
                    transition(gate, false, gate->lease_end, gate->off_reason);
        if (error != EOK)
            return error;
    }
    if (!decision.allow)
        return gate->lease_end ? permit(gate, 0, decision.hold_reason) : EOK;
    if (!renew)
        return EOK;

    uint64_t end = sample_end(gate);
    uint32_t expiry_reason = BG_HOLD_STALE_SAMPLE;
    if (settings.prediction_required && prediction_end(gate) < end) {
        end = prediction_end(gate);
        expiry_reason = BG_HOLD_PREDICTOR_DISAGREES;
    }
    uint64_t ms = end > gate->now ? (end - gate->now) / NS_PER_MS : 0;
    if (!ms)
        return gate->lease_end ? permit(gate, 0, expiry_reason) : EOK;
    int error = permit(gate, ms < LEASE_MS ? (uint32_t)ms : LEASE_MS, BG_HOLD_NONE);
    gate->off_reason = expiry_reason;
    return error;
}

static void reply_state(controller_t *gate, int rcvid)
{
    bg_decision_t decision = bg_gate_decision(gate->core);
    uint64_t total = gate->on_total;
    if (gate->lease_end && gate->now > gate->on_since)
        total += gate->now - gate->on_since;
    uint64_t elapsed = gate->now - gate->started;
    uint32_t duty = elapsed ? (uint32_t)((long double)total * DUTY_SCALE / elapsed) : 0;
    bg_state_t state = {
        .header = {BG_MSG_STATE, BG_WIRE_VERSION, 0},
        .low_mm = settings.low_mm, .high_mm = settings.high_mm,
        .phase_start_ppm = settings.phase_start_ppm, .phase_end_ppm = settings.phase_end_ppm,
        .mode = settings.mode, .beam_on = gate->lease_end != 0,
        .hold_reason = decision.allow && !gate->lease_end ? gate->off_reason : decision.hold_reason,
        .duty_ppm = duty, .counters = bg_gate_counters(gate->core)
    };
    state.counters.permits = gate->grants;
    bg_gate_last_sample(gate->core, &state.last_sample_mm, &state.last_capture_ns);
    MsgReply(rcvid, EOK, &state, sizeof(state));
}

static bool allowed_sender(int scoid)
{
    struct _client_info client;
    return ConnectClientInfo(scoid, &client, 0) == 0 && client.cred.euid == geteuid();
}

static bool accept_prediction(controller_t *gate, const bg_prediction_t *input)
{
    return gate->have_sample && input->sequence == gate->sample.sequence &&
           isfinite(input->predicted_mm) &&
           input->made_ns >= gate->sample.capture_ns && input->made_ns <= gate->now &&
           gate->now - input->made_ns <= settings.max_prediction_age_ms * NS_PER_MS &&
           gate->now - gate->sample.capture_ns <= input->delay_ms * NS_PER_MS &&
           (!gate->have_prediction || input->made_ns >= gate->prediction.made_ns);
}

static int handle_request(controller_t *gate, int rcvid, const message_t *message,
                          const struct _msg_info *info)
{
    int size = 0;
    switch (message->header.type) {
    case _IO_CONNECT:
        MsgReply(rcvid, EOK, NULL, 0);
        return EOK;
    case BG_MSG_SAMPLE:
        size = sizeof(bg_sample_t);
        break;
    case BG_MSG_PREDICTION:
        size = sizeof(bg_prediction_t);
        break;
    case BG_MSG_STATE:
        size = sizeof(bg_header_t);
        break;
    case T4_MSG_ADVANCE_CLOCK:
        if (gate->test_clock)
            size = sizeof(t4_clock_t);
        break;
    }
    int rejection = EOK;
    if (info->msglen < (int)sizeof(message->header.type))
        rejection = EMSGSIZE;
    else if (!size)
        rejection = ENOSYS;
    else if (info->msglen != size || info->srcmsglen != size)
        rejection = EMSGSIZE;
    else if (message->header.version != BG_WIRE_VERSION || message->header.reserved)
        rejection = EINVAL;
    else if (message->header.type != BG_MSG_STATE && !allowed_sender(info->scoid))
        rejection = EACCES;
    if (rejection != EOK) {
        MsgError(rcvid, rejection);
        return EOK;
    }
    if (message->header.type == BG_MSG_STATE) {
        reply_state(gate, rcvid);
        return EOK;
    }

    bool clock_request = message->header.type == T4_MSG_ADVANCE_CLOCK;
    if (gate->test_clock && (clock_request || message->header.type == BG_MSG_SAMPLE)) {
        uint64_t time = clock_request ? message->clock.now_ns : message->sample.capture_ns;
        /* Leave room for the largest prediction horizon and one expiry step. */
        if (time >= UINT64_MAX - UINT32_MAX * NS_PER_MS || (clock_request && time < gate->now)) {
            MsgError(rcvid, EINVAL);
            return EOK;
        }
        if (time > gate->now) {
            gate->now = time;
            int error = apply_decision(gate, false);
            if (error != EOK) {
                MsgError(rcvid, error);
                return error;
            }
        }
        if (clock_request) {
            MsgReply(rcvid, EOK, NULL, 0);
            return EOK;
        }
    }

    bool renew;
    if (message->header.type == BG_MSG_SAMPLE) {
        gate->sample = message->sample;
        gate->have_prediction = false;
        bg_gate_sample(gate->core, &message->sample);
        gate->have_sample = bg_gate_decision(gate->core).hold_reason != BG_HOLD_STALE_SAMPLE;
        renew = true;
    } else {
        bool current = accept_prediction(gate, &message->prediction);
        if (current) {
            gate->prediction = message->prediction;
            gate->have_prediction = true;
        }
        bg_gate_prediction(gate->core, &message->prediction);
        renew = current && (!gate->lease_end || settings.prediction_required);
    }
    int error = apply_decision(gate, renew);
    if (error == EOK)
        MsgReply(rcvid, EOK, NULL, 0);
    else
        MsgError(rcvid, error);
    return error;
}

static int run(controller_t *gate, const name_attach_t *channel)
{
    for (;;) {
        uint64_t wake = gate->lease_end;
        uint64_t stale = sample_end(gate) + 1;
        if (gate->have_sample && stale > gate->now && (!wake || stale < wake))
            wake = stale;
        if (gate->have_prediction) {
            uint64_t expires = prediction_end(gate) + 1;
            if (expires > gate->now && (!wake || expires < wake))
                wake = expires;
        }
        if (!gate->test_clock && wake &&
            TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_RECEIVE | TIMER_ABSTIME,
                                 NULL, &wake, NULL) == -1)
            return errno;

        message_t message = {0};
        struct _msg_info info;
        int rcvid = MsgReceive(channel->chid, &message, sizeof(message), &info);
        int receive_error = errno;
        int error = update_clock(gate);
        if (error == EOK)
            error = apply_decision(gate, false);
        if (error != EOK)
            return error;
        if (rcvid == -1) {
            if (receive_error != EINTR && receive_error != ETIMEDOUT)
                return receive_error;
        } else if (rcvid == 0) {
            if (message.pulse.code == _PULSE_CODE_DISCONNECT)
                ConnectDetach(message.pulse.scoid);
        } else {
            error = handle_request(gate, rcvid, &message, &info);
            if (error != EOK)
                return error;
        }
    }
}

int main(int argc, char **argv)
{
    controller_t gate = {.beam = -1, .off_reason = BG_HOLD_STALE_SAMPLE};
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--phase") == 0)
            settings.mode = BG_MODE_PHASE;
        else if (strcmp(argv[i], "--require-prediction") == 0)
            settings.prediction_required = true;
        else if (strcmp(argv[i], "--test-clock") == 0) {
#ifdef BG_ENABLE_TEST_CLOCK
            gate.test_clock = true;
#else
            fprintf(stderr, "Test clock is unavailable in gate-core\n");
            return EXIT_FAILURE;
#endif
        } else {
            fprintf(stderr, "Usage: gate-core [--phase] [--require-prediction]\n");
            return EXIT_FAILURE;
        }
    }

    const char *path = getenv("BG_JOURNAL");
    name_attach_t *channel = NULL;
    int error = bg_set_priority(BG_PRIO_GATE);
    if (error != EOK) {
        fprintf(stderr, "Set controller priority: %s\n", strerror(error));
        return EXIT_FAILURE;
    }
    error = update_clock(&gate);
    if (error != EOK)
        goto done;
    gate.started = gate.now;
    gate.core = bg_gate_init(&settings, gate_now, &gate);
    if (!gate.core) {
        error = ENOMEM;
        goto done;
    }
    gate.journal = fopen(path ? path : "gate-journal.csv", "a");
    if (!gate.journal) {
        error = errno;
        goto done;
    }
    gate.beam = bg_open_wait(BG_BEAM_PATH, O_RDWR, BG_START_WAIT_MS);
    if (gate.beam == -1) {
        error = errno;
        goto done;
    }
    error = permit(&gate, 0, BG_HOLD_STALE_SAMPLE);
    if (error != EOK)
        goto done;
    channel = name_attach(NULL, BG_GATE_NAME, 0);
    error = channel ? run(&gate, channel) : errno;

done:
    if (channel)
        name_detach(channel, 0);
    if (gate.beam != -1) {
        bg_permit_t revoke = {++gate.number, 0, BG_HOLD_PROCESS_LOST};
        devctl(gate.beam, BG_DCMD_PERMIT, &revoke, sizeof(revoke), NULL);
        close(gate.beam);
    }
    if (gate.journal)
        fclose(gate.journal);
    bg_gate_destroy(gate.core);
    fprintf(stderr, "Gate stopped: %s\n", strerror(error));
    return EXIT_FAILURE;
}
