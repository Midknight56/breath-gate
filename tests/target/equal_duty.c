#include "gate_core.h"
#include "patient.h"
#include "predictor.h"

#include <assert.h>
#include <float.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STEP_NS UINT64_C(40000000)
#define EPOCH_NS UINT64_C(1000000000)
#define SEED UINT64_C(20261202)
enum { LEARN_STEPS = 500, DELAY_STEPS = 12, DELAY_MS = 480 };

static uint64_t clock_ns(void *context)
{
    return *(const uint64_t *)context;
}

/* A delayed beam step counts where the patient is when the beam arrives. */
int main(int argc, char **argv)
{
    const char *usage = "Usage: equal_duty mode history_or_model low high [open-steps]\n";
    bool report_opens = argc == 6 && strcmp(argv[5], "open-steps") == 0;
    double low, high, padding = 0;
    if ((argc != 5 && !report_opens) || sscanf(argv[3], "%lf", &low) != 1 ||
        sscanf(argv[4], "%lf", &high) != 1 || !isfinite(low) || !isfinite(high) || low >= high) {
        fputs(usage, stderr);
        return 2;
    }
    bg_predictor_t predictor;
    char *end;
    unsigned long history = strtoul(argv[2], &end, 10);
    bool valid = end != argv[2] && !*end
               ? history <= BG_PREDICTOR_MAX_HISTORY && bg_predictor_init(&predictor, history, DELAY_MS)
               : bg_predictor_load_model(&predictor, argv[2]);
    if (!valid || predictor.delay_ms != DELAY_MS) {
        fputs(usage, stderr);
        return 2;
    }
    bool calibrate = strcmp(argv[1], "thresholds") == 0;
    bool decisions = strcmp(argv[1], "decisions") == 0;
    assert(calibrate || decisions || (sscanf(argv[1], "%lf", &padding) == 1 &&
                        isfinite(padding) && padding >= 0));

    uint64_t now = 0;
    const bg_gate_settings_t gate_settings = {
        .mode = BG_MODE_AMPLITUDE,
        .low_mm = calibrate || decisions ? -DBL_MAX : low - padding,
        .high_mm = calibrate || decisions ? DBL_MAX : high + padding,
        .prediction_required = !decisions,
        .max_sample_age_ms = 80, .max_prediction_age_ms = 40,
        .max_jump_mm = 5, .max_baseline_drift_mm = 5,
        .min_breath_period_ms = 1, .max_breath_period_ms = 30000
    };
    const bg_patient_settings_t patient_settings = {
        .seed = SEED, .dt_ns = STEP_NS, .chest_to_tumour_scale = 1,
        .target_low_mm = low, .target_high_mm = high
    };
    bg_gate_t *gate = bg_gate_init(&gate_settings, clock_ns, &now);
    bg_patient_t *patient = bg_patient_init(&patient_settings);
    assert(gate && patient);
    bool delayed[DELAY_STEPS] = {0};
    double thresholds[DELAY_STEPS] = {0};
    double mm;
    uint32_t i = 0;
    uint32_t open_inside = 0, open_outside = 0;
    size_t got;
    while ((got = fread(&mm, 1, sizeof(mm), stdin)) == sizeof(mm)) {
        assert(isfinite(mm) && i < UINT32_MAX - 1);
        now = EPOCH_NS + i * STEP_NS;
        bg_sample_t sample = {
            .header = {BG_MSG_SAMPLE, BG_WIRE_VERSION, 0},
            .sequence = i + 1, .quality = BG_QUALITY_GOOD, .capture_ns = now, .value_mm = mm
        };
        bg_gate_sample(gate, &sample);
        bg_prediction_t prediction;
        bool predicted = bg_predictor_sample(&predictor, &sample, now, &prediction);
        if (decisions) {
            /* The gate checks every condition except the finite window in this mode. */
            double row[] = {bg_gate_decision(gate).allow, predicted ? prediction.predicted_mm : NAN};
            if (fwrite(row, sizeof(row), 1, stdout) != 1)
                return 1;
            ++i;
            continue;
        }
        if (predicted)
            bg_gate_prediction(gate, &prediction);
        unsigned slot = i % DELAY_STEPS;
        if (calibrate) {
            if (delayed[slot] && mm >= low && mm <= high)
                assert(fwrite(&thresholds[slot], sizeof(double), 1, stdout) == 1);
            if (predicted) {
                double lesser = fmin(mm, prediction.predicted_mm);
                double greater = fmax(mm, prediction.predicted_mm);
                thresholds[slot] = fmax(0, fmax(low - lesser, greater - high));
            }
        } else {
            bg_patient_step(patient, mm, delayed[slot]);
        }
        delayed[slot] = i >= LEARN_STEPS && predicted && bg_gate_decision(gate).allow;
        if (report_opens && delayed[slot]) {
            bool inside = mm >= gate_settings.low_mm && mm <= gate_settings.high_mm;
            open_inside += inside;
            open_outside += !inside;
        }
        ++i;
    }
    assert(got == 0 && !ferror(stdin) && i > LEARN_STEPS + DELAY_STEPS);
    if (!calibrate && !decisions) {
        bg_patient_state_t result = bg_patient_state(patient);
        assert(result.steps == i);
        printf("%" PRIu64 " %" PRIu64, result.dose_inside_ns, result.dose_outside_ns);
        if (report_opens)
            printf(" %" PRIu32 " %" PRIu32, open_inside, open_outside);
        putchar('\n');
    }
    bg_patient_destroy(patient);
    bg_gate_destroy(gate);
    return fflush(stdout) == EOF;
}
