#include "patient.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>

static uint32_t demo_beam(void *context, uint64_t time_ns, bg_mm_t chest_mm)
{
    (void)time_ns;
    uint32_t *observed = context;
    /* The film cue reads the chest sample through the same lock step callback. */
    *observed = fabs(chest_mm) <= 0.32;
    return *observed;
}

int main(void)
{
    const bg_patient_settings_t settings = {
        .seed = 123,
        .dt_ns = 41666667,
        .lag_steps = 2,
        .chest_to_tumour_scale = 0.8,
        .target_low_mm = -0.75,
        .target_high_mm = 0.75,
    };
    bg_patient_t *patient = bg_patient_init(&settings);
    if (patient == NULL)
        return 1;

    puts("step,time_ns,chest_mm,tumour_mm,target_low_mm,target_high_mm,beam_on,dose_inside_ns,dose_outside_ns");
    for (unsigned index = 0; index < 240; ++index) {
        bg_mm_t chest = bg_patient_synthetic_chest(patient);
        uint32_t beam_on = 0;
        bg_patient_lock_step(patient, chest, demo_beam, &beam_on);
        bg_patient_state_t state = bg_patient_state(patient);
        printf("%" PRIu64 ",%" PRIu64 ",%.17g,%.17g,%.17g,%.17g,%" PRIu32
               ",%" PRIu64 ",%" PRIu64 "\n",
               state.steps, state.steps * settings.dt_ns,
               chest, state.tumour_mm, settings.target_low_mm, settings.target_high_mm,
               beam_on, state.dose_inside_ns, state.dose_outside_ns);
    }
    bg_patient_destroy(patient);
    return fflush(stdout) == EOF ? 1 : 0;
}
