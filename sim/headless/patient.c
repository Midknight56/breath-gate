#include "patient.h"

#include <math.h>
#include <stdlib.h>

static const uint64_t breath_period_ns = UINT64_C(4000000000);

struct bg_patient {
    bg_patient_settings_t settings;
    bg_patient_state_t state;
    uint64_t noise;
    uint64_t phase_ns;
    uint64_t phase_step_ns;
    uint32_t next_lag_slot;
    bg_mm_t history[];
};

static uint64_t next_noise(uint64_t seed)
{
    return seed * UINT64_C(6364136223846793005) + UINT64_C(1442695040888963407);
}

bg_patient_t *bg_patient_init(const bg_patient_settings_t *settings)
{
    if (settings == NULL || settings->dt_ns == 0 ||
        !isfinite(settings->chest_to_tumour_scale) ||
        !isfinite(settings->target_low_mm) || !isfinite(settings->target_high_mm) ||
        settings->target_low_mm > settings->target_high_mm)
        return NULL;

    size_t lag = settings->lag_steps;
    if (lag != 0 && sizeof(bg_mm_t) > (SIZE_MAX - sizeof(bg_patient_t)) / lag)
        return NULL;

    bg_patient_t *patient = calloc(1, sizeof(*patient) + lag * sizeof(bg_mm_t));
    if (patient != NULL) {
        patient->settings = *settings;
        patient->noise = next_noise(settings->seed);
        patient->phase_step_ns = settings->dt_ns % breath_period_ns;
    }
    return patient;
}

void bg_patient_destroy(bg_patient_t *patient)
{
    free(patient);
}

void bg_patient_step(bg_patient_t *patient, bg_mm_t chest_mm, uint32_t beam_on)
{
    const bg_patient_settings_t *settings = &patient->settings;
    bg_mm_t delayed_chest = chest_mm;
    if (settings->lag_steps != 0) {
        uint32_t slot = patient->next_lag_slot;
        delayed_chest = patient->history[slot];
        patient->history[slot] = chest_mm;
        patient->next_lag_slot = (slot + 1) % settings->lag_steps;
    }
    bg_patient_state_t *state = &patient->state;
    state->tumour_mm = delayed_chest * settings->chest_to_tumour_scale;
    ++state->steps;
    patient->phase_ns = (patient->phase_ns + patient->phase_step_ns) % breath_period_ns;
    patient->noise = next_noise(patient->noise);

    if (beam_on == 0)
        return;
    if (state->tumour_mm >= settings->target_low_mm &&
        state->tumour_mm <= settings->target_high_mm)
        state->dose_inside_ns += settings->dt_ns;
    else
        state->dose_outside_ns += settings->dt_ns;
}

bg_patient_state_t bg_patient_state(const bg_patient_t *patient)
{
    return patient->state;
}

bg_mm_t bg_patient_synthetic_chest(const bg_patient_t *patient)
{
    const double turn = 6.28318530717958647692;
    double phase = turn * (double)patient->phase_ns / (double)breath_period_ns;
    double noise = (double)(patient->noise >> 40) / 16777216.0 - 0.5;
    return 2.0 * sin(phase) + 0.5 * noise;
}

void bg_patient_lock_step(bg_patient_t *patient, bg_mm_t chest_mm,
                          bg_patient_beam_fn read_beam, void *context)
{
    uint64_t time_ns = (patient->state.steps + 1) * patient->settings.dt_ns;
    uint32_t beam_on = read_beam == NULL ? 0 : read_beam(context, time_ns, chest_mm);
    bg_patient_step(patient, chest_mm, beam_on);
}
