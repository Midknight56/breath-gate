#include "gate_core.h"

#include <math.h>
#include <stdbool.h>
#include <stdlib.h>

#define NS_PER_MS UINT64_C(1000000)
#define PHASE_SCALE UINT64_C(1000000)

typedef struct {
    uint64_t start_ns;
    uint64_t trough_ns;
    uint64_t period_ns;
    bool falling;
    bool have_trough;
    bool irregular;
} bg_breath_t;

struct bg_gate {
    bg_gate_settings_t settings;
    bg_now_ns_fn now_ns;
    void *clock_context;
    bg_sample_t sample;
    bg_prediction_t prediction;
    bg_breath_t breath;
    bg_mm_t baseline_mm;
    bool have_capture;
    bool sample_usable;
    bool have_prediction;
    bool counted_allow; /* how the current reading is counted: accepted or held */
    bool have_baseline;
    bool drift;
    bool jump;
    bg_decision_t decision;
    bg_counters_t counts;
};

static bool valid_settings(const bg_gate_settings_t *settings)
{
    return settings &&
           (settings->mode == BG_MODE_AMPLITUDE || settings->mode == BG_MODE_PHASE) &&
           isfinite(settings->low_mm) && isfinite(settings->high_mm) &&
           settings->low_mm <= settings->high_mm &&
           settings->phase_start_ppm < PHASE_SCALE &&
           settings->phase_end_ppm < PHASE_SCALE &&
           settings->prediction_required <= 1 &&
           isfinite(settings->max_jump_mm) && settings->max_jump_mm >= 0 &&
           isfinite(settings->max_baseline_drift_mm) &&
           settings->max_baseline_drift_mm >= 0 &&
           settings->min_breath_period_ms > 0 &&
           settings->min_breath_period_ms <= settings->max_breath_period_ms;
}

bg_gate_t *bg_gate_init(const bg_gate_settings_t *settings, bg_now_ns_fn now_ns,
                        void *clock_context)
{
    if (!now_ns || !valid_settings(settings))
        return NULL;
    bg_gate_t *gate = calloc(1, sizeof(*gate));
    if (!gate)
        return NULL;
    gate->settings = *settings;
    gate->now_ns = now_ns;
    gate->clock_context = clock_context;
    gate->decision.hold_reason = BG_HOLD_STALE_SAMPLE;
    return gate;
}

void bg_gate_destroy(bg_gate_t *gate)
{
    free(gate);
}

static bool fresh(uint64_t timestamp, uint64_t now, uint32_t max_age_ms)
{
    return timestamp <= now && now - timestamp <= max_age_ms * NS_PER_MS;
}

static bool valid_header(bg_header_t header, uint16_t type)
{
    return header.type == type && header.version == BG_WIRE_VERSION && !header.reserved;
}

static bool in_band(const bg_gate_settings_t *settings, bg_mm_t position)
{
    return position >= settings->low_mm && position <= settings->high_mm;
}

static void record_trough(bg_gate_t *gate)
{
    bg_breath_t *breath = &gate->breath;
    if (breath->have_trough) {
        uint64_t period = gate->sample.capture_ns - breath->trough_ns;
        breath->irregular = period < gate->settings.min_breath_period_ms * NS_PER_MS ||
                            period > gate->settings.max_breath_period_ms * NS_PER_MS;
        breath->period_ns = breath->irregular ? 0 : period;
    }
    breath->have_trough = true;
    breath->trough_ns = gate->sample.capture_ns;
    if (!gate->have_baseline) {
        gate->have_baseline = true;
        gate->baseline_mm = gate->sample.value_mm;
    }
    gate->drift = fabs(gate->sample.value_mm - gate->baseline_mm) >
                  gate->settings.max_baseline_drift_mm;
}

static void track_sample(bg_gate_t *gate, const bg_sample_t *sample)
{
    bool continuous = gate->sample_usable &&
                      fresh(gate->sample.capture_ns, sample->capture_ns,
                            gate->settings.max_sample_age_ms);
    gate->jump = continuous &&
                 fabs(sample->value_mm - gate->sample.value_mm) > gate->settings.max_jump_mm;
    if (!continuous || gate->jump) {
        gate->breath = (bg_breath_t){ .start_ns = sample->capture_ns };
    } else if (sample->value_mm < gate->sample.value_mm) {
        gate->breath.falling = true;
    } else if (sample->value_mm > gate->sample.value_mm && gate->breath.falling) {
        record_trough(gate);
        gate->breath.falling = false;
    }
}

/* The first time when a phase value is reached, rounded up to a whole ns. */
static uint64_t phase_boundary(uint64_t period, uint64_t phase)
{
    return (period / PHASE_SCALE) * phase +
           ((period % PHASE_SCALE) * phase + PHASE_SCALE - 1) / PHASE_SCALE;
}

static bool in_phase(const bg_gate_t *gate)
{
    const bg_breath_t *breath = &gate->breath;
    uint64_t since_trough = gate->sample.capture_ns - breath->trough_ns;
    uint64_t offset = since_trough % breath->period_ns;
    bool past_start = offset >= phase_boundary(breath->period_ns, gate->settings.phase_start_ppm);
    bool within_end = offset < phase_boundary(breath->period_ns, gate->settings.phase_end_ppm + 1);
    return gate->settings.phase_start_ppm <= gate->settings.phase_end_ppm
           ? past_start && within_end : past_start || within_end;
}

static bool fresh_prediction(const bg_gate_t *gate, const bg_prediction_t *prediction,
                             uint64_t now)
{
    return fresh(prediction->made_ns, now, gate->settings.max_prediction_age_ms) &&
           prediction->made_ns >= gate->sample.capture_ns &&
           fresh(gate->sample.capture_ns, now, prediction->delay_ms);
}

static uint32_t hold_reason(bg_gate_t *gate, uint64_t now)
{
    const bg_gate_settings_t *settings = &gate->settings;
    const bg_breath_t *breath = &gate->breath;
    if (!gate->sample_usable ||
        !fresh(gate->sample.capture_ns, now, settings->max_sample_age_ms)) {
        gate->sample_usable = false;
        gate->have_prediction = false;
        return BG_HOLD_STALE_SAMPLE;
    }
    if (gate->jump)
        return BG_HOLD_COUGH_OR_JUMP;
    uint64_t breath_start = breath->have_trough ? breath->trough_ns : breath->start_ns;
    if (breath->irregular || !fresh(breath_start, now, settings->max_breath_period_ms) ||
        (settings->mode == BG_MODE_PHASE && !breath->period_ns))
        return BG_HOLD_IRREGULAR_BREATH;
    if (gate->drift)
        return BG_HOLD_BASELINE_DRIFT;
    bool inside = settings->mode == BG_MODE_PHASE ? in_phase(gate)
                                                 : in_band(settings, gate->sample.value_mm);
    if (!inside)
        return BG_HOLD_OUT_OF_WINDOW;
    if (gate->have_prediction && fresh_prediction(gate, &gate->prediction, now)) {
        if (!in_band(settings, gate->prediction.predicted_mm))
            return BG_HOLD_PREDICTOR_DISAGREES;
    } else if (settings->prediction_required) {
        return BG_HOLD_PREDICTOR_DISAGREES;
    }
    return BG_HOLD_NONE;
}

static void update_decision(bg_gate_t *gate, uint64_t now)
{
    uint32_t reason = hold_reason(gate, now);
    bool allow = reason == BG_HOLD_NONE;
    if (reason == BG_HOLD_STALE_SAMPLE && gate->decision.hold_reason != reason)
        ++gate->counts.stale;
    if (gate->decision.allow != allow)
        ++gate->counts.transitions;
    gate->decision = (bg_decision_t){ .allow = allow, .hold_reason = reason };
}

void bg_gate_sample(bg_gate_t *gate, const bg_sample_t *sample)
{
    uint64_t now = gate->now_ns(gate->clock_context);
    gate->have_prediction = false;
    if (sample && valid_header(sample->header, BG_MSG_SAMPLE) &&
        sample->quality == BG_QUALITY_GOOD && isfinite(sample->value_mm) &&
        fresh(sample->capture_ns, now, gate->settings.max_sample_age_ms) &&
        (!gate->have_capture || sample->capture_ns > gate->sample.capture_ns)) {
        track_sample(gate, sample);
        gate->sample = *sample;
        gate->sample_usable = true;
        gate->have_capture = true;
    } else {
        gate->sample_usable = false;
    }
    ++gate->counts.samples;
    update_decision(gate, now);
    gate->counted_allow = gate->decision.allow;
    if (gate->counted_allow)
        ++gate->counts.accepted;
    else
        ++gate->counts.held;
}

/* A reading's own prediction can change its decision after the reading arrived.
 * Move its count so each reading counts once, by the decision its prediction gave. */
static void recount_reading(bg_gate_t *gate)
{
    if (gate->decision.allow == gate->counted_allow)
        return;
    if (gate->decision.allow) {
        --gate->counts.held;
        ++gate->counts.accepted;
    } else {
        --gate->counts.accepted;
        ++gate->counts.held;
    }
    gate->counted_allow = gate->decision.allow;
}

void bg_gate_prediction(bg_gate_t *gate, const bg_prediction_t *prediction)
{
    uint64_t now = gate->now_ns(gate->clock_context);
    ++gate->counts.predictions;
    if (prediction && gate->sample_usable && valid_header(prediction->header, BG_MSG_PREDICTION) &&
        prediction->sequence == gate->sample.sequence && isfinite(prediction->predicted_mm) &&
        fresh_prediction(gate, prediction, now) &&
        (!gate->have_prediction || prediction->made_ns >= gate->prediction.made_ns)) {
        gate->prediction = *prediction;
        gate->have_prediction = true;
        update_decision(gate, now);
        recount_reading(gate);
        return;
    }
    update_decision(gate, now);
}

bg_decision_t bg_gate_decision(bg_gate_t *gate)
{
    update_decision(gate, gate->now_ns(gate->clock_context));
    return gate->decision;
}

bg_counters_t bg_gate_counters(const bg_gate_t *gate)
{
    return gate->counts;
}

void bg_gate_last_sample(const bg_gate_t *gate, bg_mm_t *value_mm, uint64_t *capture_ns)
{
    *value_mm = gate->sample.value_mm;
    *capture_ns = gate->sample.capture_ns;
}
