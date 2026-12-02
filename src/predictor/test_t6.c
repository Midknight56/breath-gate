#include "predictor.h"
#include "gate_core.h"
#include "patient.h"

#include <assert.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define STEP_NS UINT64_C(40000000)
#define EPOCH_NS UINT64_C(1000000000)
#define LEARN_STEPS 500u
#define DELAY_STEPS 12u
#define SEED UINT64_C(20261202)

static uint64_t clock_ns(void *context)
{
    return *(uint64_t *)context;
}

static bg_sample_t sample_at(uint32_t index, double mm)
{
    return (bg_sample_t){
        .header = {BG_MSG_SAMPLE, BG_WIRE_VERSION, 0},
        .sequence = index + 1, .quality = BG_QUALITY_GOOD,
        .capture_ns = EPOCH_NS + index * STEP_NS, .value_mm = mm
    };
}

static bg_gate_t *make_gate(uint64_t *now, double low, double high)
{
    const bg_gate_settings_t settings = {
        .mode = BG_MODE_AMPLITUDE, .low_mm = low, .high_mm = high,
        .max_sample_age_ms = 80, .max_prediction_age_ms = 40,
        .max_jump_mm = 5, .max_baseline_drift_mm = 5,
        .min_breath_period_ms = 1, .max_breath_period_ms = 30000
    };
    bg_gate_t *gate = bg_gate_init(&settings, clock_ns, now);
    assert(gate);
    return gate;
}

static void test_messages(void)
{
    bg_predictor_t predictor;
    assert(bg_predictor_init(&predictor, 8, 480));
    bg_prediction_t prediction;
    uint64_t now = 0;
    bg_gate_t *gate = make_gate(&now, -1, 1);
    for (uint32_t i = 0; i < 8; ++i) {
        bg_sample_t sample = sample_at(i, (double)i / 10);
        now = sample.capture_ns;
        bg_gate_sample(gate, &sample);
        assert(bg_predictor_sample(&predictor, &sample, now, &prediction) == (i == 7));
    }
    assert(prediction.header.type == BG_MSG_PREDICTION);
    assert(prediction.header.version == BG_WIRE_VERSION && !prediction.header.reserved);
    assert(prediction.sequence == 8 && prediction.delay_ms == 480 && prediction.made_ns == now);
    assert(fabs(prediction.predicted_mm - 1.9) < 1e-10);
    assert(bg_gate_decision(gate).allow);

    bg_prediction_t wrong = prediction;
    ++wrong.sequence;
    bg_gate_prediction(gate, &wrong);
    assert(bg_gate_decision(gate).allow);
    now += STEP_NS + 1;
    bg_gate_prediction(gate, &prediction);
    assert(bg_gate_decision(gate).allow);
    prediction.made_ns = now;
    bg_gate_prediction(gate, &prediction);
    assert(bg_gate_decision(gate).hold_reason == BG_HOLD_PREDICTOR_DISAGREES);

    bg_sample_t outside = sample_at(9, 2);
    now = outside.capture_ns;
    bg_gate_sample(gate, &outside);
    prediction.sequence = outside.sequence;
    prediction.made_ns = now;
    prediction.predicted_mm = 0;
    bg_gate_prediction(gate, &prediction);
    assert(bg_gate_decision(gate).hold_reason == BG_HOLD_OUT_OF_WINDOW);
    bg_gate_destroy(gate);

    bg_sample_t late = sample_at(8, 2);
    assert(!bg_predictor_sample(&predictor, &late, late.capture_ns + 12 * STEP_NS + 1, &prediction));
    bg_sample_t next = sample_at(9, 0);
    assert(!bg_predictor_sample(&predictor, &next, next.capture_ns, &prediction));
    assert(!bg_predictor_init(&predictor, 1, 480));
    assert(!bg_predictor_init(&predictor, 33, 480));
    assert(!bg_predictor_init(&predictor, 8, 0));
    puts("PASS: forecast, late proposal, matching sample and measured window");
}

static int dose(unsigned history, double low, double high)
{
    uint64_t now = 0;
    bg_gate_t *gates[] = {make_gate(&now, low, high), make_gate(&now, low, high)};
    const bg_patient_settings_t settings = {
        .seed = SEED, .dt_ns = STEP_NS, .lag_steps = 0,
        .chest_to_tumour_scale = 1, .target_low_mm = low, .target_high_mm = high
    };
    bg_patient_t *patients[] = {bg_patient_init(&settings), bg_patient_init(&settings)};
    assert(patients[0] && patients[1]);
    bg_predictor_t predictor;
    assert(bg_predictor_init(&predictor, history, 480));
    uint32_t delayed[2][DELAY_STEPS] = {{0}};
    double mm;
    uint32_t i = 0;
    size_t got;
    while ((got = fread(&mm, 1, sizeof(mm), stdin)) == sizeof(mm)) {
        assert(isfinite(mm) && i < UINT32_MAX - 1);
        bg_sample_t sample = sample_at(i, mm);
        now = sample.capture_ns;
        bg_gate_sample(gates[0], &sample);
        bg_gate_sample(gates[1], &sample);
        bg_prediction_t prediction;
        if (bg_predictor_sample(&predictor, &sample, now, &prediction)) {
            bg_gate_prediction(gates[1], &prediction);
        } else {
            assert(i < history - 1);
        }
        unsigned slot = i % DELAY_STEPS;
        for (unsigned run = 0; run < 2; ++run) {
            bg_patient_step(patients[run], mm, delayed[run][slot]);
            delayed[run][slot] = i >= LEARN_STEPS && bg_gate_decision(gates[run]).allow;
        }
        ++i;
    }
    assert(got == 0 && !ferror(stdin) && i > LEARN_STEPS + DELAY_STEPS);
    for (unsigned run = 0; run < 2; ++run) {
        bg_patient_state_t result = bg_patient_state(patients[run]);
        assert(result.steps == i);
        printf("%" PRIu64 " %" PRIu64 "\n", result.dose_inside_ns, result.dose_outside_ns);
        bg_patient_destroy(patients[run]);
        bg_gate_destroy(gates[run]);
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 1) {
        test_messages();
        return 0;
    }
    unsigned history;
    double low, high;
    assert(argc == 5 && strcmp(argv[1], "--dose") == 0);
    assert(sscanf(argv[2], "%u", &history) == 1 && sscanf(argv[3], "%lf", &low) == 1 &&
           sscanf(argv[4], "%lf", &high) == 1 && low < high);
    return dose(history, low, high);
}
