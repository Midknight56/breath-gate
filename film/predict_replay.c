/* Copyright 2026 Adrian Ferguson */
/* SPDX-License-Identifier: Apache-2.0 */
#include "gate_core.h"
#include "predictor.h"
#include "trace.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

static uint64_t clock_ns(void *context)
{
    return *(const uint64_t *)context;
}

int main(int argc, char **argv)
{
    assert(argc == 4);
    FILE *input = fopen(argv[1], "r");
    tracker_trace_t trace;
    assert(input && tracker_trace_read(input, &trace) == 0);
    fclose(input);
    bg_predictor_t predictors[2];
    assert(bg_predictor_load_model(&predictors[0], argv[2]) && !predictors[0].linear);
    assert(bg_predictor_load_model(&predictors[1], argv[3]) && predictors[1].linear);
    assert(predictors[0].history == 8 && predictors[1].history == 32);

    uint64_t now = 0;
    /* Match the live controller settings. */
    bg_gate_settings_t settings = {
        .mode = BG_MODE_AMPLITUDE, .low_mm = -3, .high_mm = 3,
        .phase_start_ppm = 0, .phase_end_ppm = 399999,
        .max_sample_age_ms = 100, .max_prediction_age_ms = 100,
        .max_jump_mm = 5, .max_baseline_drift_mm = 4,
        .min_breath_period_ms = 500, .max_breath_period_ms = 10000
    };
    bg_gate_t *gates[3];
    for (unsigned arm = 0; arm < 3; ++arm) {
        settings.prediction_required = arm != 0;
        gates[arm] = bg_gate_init(&settings, clock_ns, &now);
        assert(gates[arm]);
    }

    bg_prediction_t previous[2] = {0};
    for (size_t i = 0; i < trace.count; ++i) {
        now = UINT64_C(1000000000) + tracker_offset_ns(i, trace.header.rate_hz);
        bg_sample_t sample = {
            .header = {BG_MSG_SAMPLE, BG_WIRE_VERSION, 0}, .sequence = (uint32_t)(i + 1),
            .quality = BG_QUALITY_GOOD, .capture_ns = now, .value_mm = trace.values[i]
        };
        for (unsigned arm = 0; arm < 3; ++arm)
            bg_gate_sample(gates[arm], &sample);

        double estimates[2] = {NAN, NAN};
        for (unsigned j = 0; j < 2; ++j) {
            bg_prediction_t prediction;
            assert(!bg_gate_decision(gates[j + 1]).allow);
            if (previous[j].header.type == BG_MSG_PREDICTION) {
                bg_gate_prediction(gates[j + 1], &previous[j]);
                assert(!bg_gate_decision(gates[j + 1]).allow);
            }
            if (bg_predictor_sample(&predictors[j], &sample, now, &prediction)) {
                assert(prediction.delay_ms == 480 && prediction.sequence == sample.sequence);
                bg_gate_prediction(gates[j + 1], &prediction);
                previous[j] = prediction;
                estimates[j] = prediction.predicted_mm;
            }
        }
        bool off = bg_gate_decision(gates[0]).allow;
        bool baseline = bg_gate_decision(gates[1]).allow;
        bool trained = bg_gate_decision(gates[2]).allow;
        assert(off || (!baseline && !trained));
        printf("%d %d %d %.17g %.17g\n", off, baseline, trained, estimates[0], estimates[1]);
    }
    for (unsigned arm = 0; arm < 3; ++arm)
        bg_gate_destroy(gates[arm]);
    tracker_trace_free(&trace);
    return fflush(stdout) == EOF;
}
