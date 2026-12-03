#include "gate_core.h"
#include "test.h"

#include <math.h>
#include <stdlib.h>

#define NS_PER_MS UINT64_C(1000000)

typedef struct {
    uint64_t now;
    uint32_t sequence;
    bg_gate_t *gate;
} fixture_t;

static const bg_gate_settings_t defaults = {
    .mode = BG_MODE_AMPLITUDE,
    .low_mm = -2,
    .high_mm = 2,
    .phase_start_ppm = 875000,
    .phase_end_ppm = 125000,
    .max_sample_age_ms = 300,
    .max_prediction_age_ms = 50,
    .max_jump_mm = 6,
    .max_baseline_drift_mm = 1,
    .min_breath_period_ms = 300,
    .max_breath_period_ms = 600
};

static uint64_t now_ns(void *context)
{
    return ((fixture_t *)context)->now;
}

static void start(fixture_t *f, bg_gate_settings_t settings)
{
    *f = (fixture_t){0};
    f->gate = bg_gate_init(&settings, now_ns, f);
    if (!f->gate) {
        fputs("T1 could not create a gate with valid settings\n", stderr);
        exit(EXIT_FAILURE);
    }
}

static void expect(fixture_t *f, uint32_t reason)
{
    bg_decision_t decision = bg_gate_decision(f->gate);
    if (decision.hold_reason != reason || decision.allow != (reason == BG_HOLD_NONE))
        fprintf(stderr, "At %llu ms: allow %u, reason %u, expected reason %u\n",
                (unsigned long long)(f->now / NS_PER_MS),
                decision.allow, decision.hold_reason, reason);
    BG_CHECK(decision.hold_reason == reason);
    BG_CHECK(decision.allow == (reason == BG_HOLD_NONE));
}

static void send_sample(fixture_t *f, uint64_t capture, uint32_t quality, bg_mm_t value)
{
    bg_sample_t msg = {
        .header = { BG_MSG_SAMPLE, BG_WIRE_VERSION, 0 },
        .sequence = ++f->sequence,
        .quality = quality,
        .capture_ns = capture,
        .value_mm = value
    };
    bg_gate_sample(f->gate, &msg);
}

static void sample(fixture_t *f, uint64_t ms, bg_mm_t value)
{
    f->now = ms * NS_PER_MS;
    send_sample(f, f->now, BG_QUALITY_GOOD, value);
}

static void send_prediction(fixture_t *f, uint32_t sequence, uint64_t made, bg_mm_t value)
{
    bg_prediction_t msg = {
        .header = { BG_MSG_PREDICTION, BG_WIRE_VERSION, 0 },
        .sequence = sequence,
        .delay_ms = 100,
        .made_ns = made,
        .predicted_mm = value
    };
    bg_gate_prediction(f->gate, &msg);
}

static void amplitude_and_expiry(void)
{
    fixture_t f;
    bg_gate_settings_t settings = defaults;
    settings.max_sample_age_ms = 100;
    start(&f, settings);
    expect(&f, BG_HOLD_STALE_SAMPLE);
    sample(&f, 0, -2);
    expect(&f, BG_HOLD_NONE);
    sample(&f, 20, -2.01);
    expect(&f, BG_HOLD_OUT_OF_WINDOW);
    sample(&f, 40, 2);
    expect(&f, BG_HOLD_NONE);
    sample(&f, 60, 2.01);
    expect(&f, BG_HOLD_OUT_OF_WINDOW);
    sample(&f, 80, 0);
    expect(&f, BG_HOLD_NONE);

    f.now += 100 * NS_PER_MS;
    expect(&f, BG_HOLD_NONE);
    ++f.now;
    expect(&f, BG_HOLD_STALE_SAMPLE);
    expect(&f, BG_HOLD_STALE_SAMPLE);
    bg_counters_t counts = bg_gate_counters(f.gate);
    BG_CHECK(counts.samples == 5);
    BG_CHECK(counts.accepted == 3);
    BG_CHECK(counts.held == 2);
    BG_CHECK(counts.stale == 1);
    BG_CHECK(counts.predictions == 0);
    BG_CHECK(counts.permits == 0);
    BG_CHECK(counts.transitions == 6);
    bg_gate_destroy(f.gate);
}

static void invalid_input(void)
{
    fixture_t f;
    start(&f, defaults);
    sample(&f, 100, 0);
    expect(&f, BG_HOLD_NONE);
    f.now += NS_PER_MS;
    send_sample(&f, 100 * NS_PER_MS, BG_QUALITY_GOOD, 0);
    expect(&f, BG_HOLD_STALE_SAMPLE);
    send_sample(&f, f.now + 1, BG_QUALITY_GOOD, 0);
    expect(&f, BG_HOLD_STALE_SAMPLE);
    send_sample(&f, f.now, 0, 0);
    expect(&f, BG_HOLD_STALE_SAMPLE);
    send_sample(&f, f.now, BG_QUALITY_GOOD, NAN);
    expect(&f, BG_HOLD_STALE_SAMPLE);
    sample(&f, 102, 0);
    expect(&f, BG_HOLD_NONE);
    bg_gate_destroy(f.gate);

    bg_gate_settings_t bad = defaults;
    bad.low_mm = NAN;
    BG_CHECK(bg_gate_init(&bad, now_ns, &f) == NULL);
    bad = defaults;
    bad.phase_end_ppm = 1000000;
    bad.mode = BG_MODE_PHASE;
    BG_CHECK(bg_gate_init(&bad, now_ns, &f) == NULL);
    BG_CHECK(bg_gate_init(&defaults, NULL, &f) == NULL);
}

static void trough(fixture_t *f, uint64_t ms, bg_mm_t low)
{
    sample(f, ms - 50, low + 1);
    sample(f, ms, low);
    sample(f, ms + 50, low + 1);
}

static void phase_window(void)
{
    fixture_t f;
    bg_gate_settings_t settings = defaults;
    settings.mode = BG_MODE_PHASE;
    start(&f, settings);
    trough(&f, 100, -1);
    expect(&f, BG_HOLD_IRREGULAR_BREATH);
    sample(&f, 240, 1);
    trough(&f, 500, -1);
    expect(&f, BG_HOLD_NONE);
    sample(&f, 551, 0.1);
    expect(&f, BG_HOLD_OUT_OF_WINDOW);
    f.now = 640 * NS_PER_MS;
    expect(&f, BG_HOLD_OUT_OF_WINDOW);
    sample(&f, 740, 1);
    sample(&f, 849, 0.5);
    expect(&f, BG_HOLD_OUT_OF_WINDOW);
    sample(&f, 850, 0.4);
    expect(&f, BG_HOLD_NONE);
    sample(&f, 900, -1);
    expect(&f, BG_HOLD_NONE);
    sample(&f, 950, 0);
    expect(&f, BG_HOLD_NONE);
    bg_gate_destroy(f.gate);
}

static void jump_and_breath_period(void)
{
    fixture_t f;
    start(&f, defaults);
    sample(&f, 0, 0);
    sample(&f, 50, 6);
    expect(&f, BG_HOLD_OUT_OF_WINDOW);
    sample(&f, 100, -1);
    expect(&f, BG_HOLD_COUGH_OR_JUMP);
    sample(&f, 150, -0.5);
    expect(&f, BG_HOLD_NONE);
    bg_gate_destroy(f.gate);

    start(&f, defaults);
    trough(&f, 100, -1);
    sample(&f, 200, 1);
    trough(&f, 350, -1);
    expect(&f, BG_HOLD_IRREGULAR_BREATH);
    sample(&f, 500, 1);
    trough(&f, 650, -1);
    expect(&f, BG_HOLD_NONE);
    for (uint64_t ms = 750; ms <= 1250; ms += 50)
        sample(&f, ms, 0);
    expect(&f, BG_HOLD_NONE);
    ++f.now;
    expect(&f, BG_HOLD_IRREGULAR_BREATH);
    sample(&f, 1270, 0);
    expect(&f, BG_HOLD_IRREGULAR_BREATH);
    bg_gate_destroy(f.gate);
}

static void baseline_drift(void)
{
    fixture_t f;
    start(&f, defaults);
    trough(&f, 100, -1.5);
    sample(&f, 250, 1);
    trough(&f, 500, -0.5);
    expect(&f, BG_HOLD_NONE);
    sample(&f, 650, 1.8);
    trough(&f, 900, 0.5);
    expect(&f, BG_HOLD_BASELINE_DRIFT);
    sample(&f, 1050, 1.8);
    trough(&f, 1300, -1.25);
    expect(&f, BG_HOLD_NONE);
    bg_gate_destroy(f.gate);
}

static void predictions(void)
{
    fixture_t f;
    start(&f, defaults);
    sample(&f, 100, 0);
    expect(&f, BG_HOLD_NONE);
    send_prediction(&f, f.sequence + 1, f.now, 3);
    send_prediction(&f, f.sequence, f.now + 1, 3);
    send_prediction(&f, f.sequence, f.now - 1, 3);
    expect(&f, BG_HOLD_NONE);
    send_prediction(&f, f.sequence, f.now, 3);
    expect(&f, BG_HOLD_PREDICTOR_DISAGREES);
    f.now += 50 * NS_PER_MS;
    expect(&f, BG_HOLD_PREDICTOR_DISAGREES);
    ++f.now;
    expect(&f, BG_HOLD_NONE);
    send_prediction(&f, f.sequence, 100 * NS_PER_MS, 3);
    expect(&f, BG_HOLD_NONE);
    sample(&f, 160, 3);
    send_prediction(&f, f.sequence, f.now, 0);
    expect(&f, BG_HOLD_OUT_OF_WINDOW);
    BG_CHECK(bg_gate_counters(f.gate).predictions == 6);
    /* Each reading counts once, by the decision its own prediction gave. */
    BG_CHECK(bg_gate_counters(f.gate).accepted == 0);
    BG_CHECK(bg_gate_counters(f.gate).held == 2);
    bg_gate_destroy(f.gate);

    bg_gate_settings_t settings = defaults;
    settings.prediction_required = 1;
    start(&f, settings);
    sample(&f, 100, 0);
    expect(&f, BG_HOLD_PREDICTOR_DISAGREES);
    send_prediction(&f, f.sequence, f.now, 2);
    expect(&f, BG_HOLD_NONE);
    f.now += 20 * NS_PER_MS;
    send_prediction(&f, f.sequence, f.now, -2);
    expect(&f, BG_HOLD_NONE);
    send_prediction(&f, f.sequence, f.now - NS_PER_MS, 3);
    expect(&f, BG_HOLD_NONE);
    f.now += 50 * NS_PER_MS + 1;
    expect(&f, BG_HOLD_PREDICTOR_DISAGREES);
    sample(&f, 180, 0);
    send_prediction(&f, f.sequence - 1, f.now, 0);
    expect(&f, BG_HOLD_PREDICTOR_DISAGREES);
    send_prediction(&f, f.sequence, f.now, NAN);
    expect(&f, BG_HOLD_PREDICTOR_DISAGREES);
    BG_CHECK(bg_gate_counters(f.gate).accepted == 1);
    BG_CHECK(bg_gate_counters(f.gate).held == 1);
    bg_gate_destroy(f.gate);
}

static void latest_accepted_sample(void)
{
    fixture_t f;
    start(&f, defaults);
    bg_state_t state = { .last_sample_mm = 99, .last_capture_ns = 99 };
    bg_gate_last_sample(f.gate, &state.last_sample_mm, &state.last_capture_ns);
    BG_CHECK(state.last_sample_mm == 0);
    BG_CHECK(state.last_capture_ns == 0);

    sample(&f, 100, 0.5);
    bg_gate_last_sample(f.gate, &state.last_sample_mm, &state.last_capture_ns);
    BG_CHECK(state.last_sample_mm == 0.5);
    BG_CHECK(state.last_capture_ns == 100 * NS_PER_MS);

    sample(&f, 150, 3.25);
    expect(&f, BG_HOLD_OUT_OF_WINDOW);
    f.now = 170 * NS_PER_MS;
    send_sample(&f, f.now, 0, 1);
    send_sample(&f, 149 * NS_PER_MS, BG_QUALITY_GOOD, 1);
    f.now = 500 * NS_PER_MS;
    expect(&f, BG_HOLD_STALE_SAMPLE);
    bg_gate_last_sample(f.gate, &state.last_sample_mm, &state.last_capture_ns);
    BG_CHECK(state.last_sample_mm == 3.25);
    BG_CHECK(state.last_capture_ns == 150 * NS_PER_MS);
    bg_gate_destroy(f.gate);
}

int main(void)
{
    amplitude_and_expiry();
    invalid_input();
    phase_window();
    jump_and_breath_period();
    baseline_drift();
    predictions();
    latest_accepted_sample();
    fputs("T1: ", stdout);
    return bg_test_result();
}
