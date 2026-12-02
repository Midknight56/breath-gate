/* Copyright 2026 Adrian Ferguson */
/* SPDX-License-Identifier: Apache-2.0 */
#include "patient.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    enum { frames = 240, lag = 2 };
    double chest[frames + lag];
    for (unsigned i = 0; i < frames + lag; ++i) {
        if (scanf("%lf", &chest[i]) != 1 || !isfinite(chest[i]))
            return EXIT_FAILURE;
    }

    const bg_patient_settings_t settings = {
        .seed = 123, .dt_ns = 41666667, .lag_steps = lag,
        .chest_to_tumour_scale = 0.8,
        .target_low_mm = -0.75, .target_high_mm = 0.75,
    };
    bg_patient_t *patient = bg_patient_init(&settings);
    if (patient == NULL)
        return EXIT_FAILURE;
    for (unsigned i = 0; i < lag; ++i)
        bg_patient_step(patient, chest[i], 0);

    puts("step,time_ns,chest_mm,tumour_mm,target_low_mm,target_high_mm,beam_on,dose_inside_ns,dose_outside_ns");
    for (unsigned i = 0; i < frames; ++i) {
        double tumour = chest[i] * settings.chest_to_tumour_scale;
        unsigned beam = tumour >= settings.target_low_mm && tumour <= settings.target_high_mm;
        bg_patient_step(patient, chest[i + lag], beam);
        bg_patient_state_t state = bg_patient_state(patient);
        if (tumour != state.tumour_mm || state.dose_outside_ns != 0) {
            bg_patient_destroy(patient);
            return EXIT_FAILURE;
        }
        printf("%u,%" PRIu64 ",%.10f,%.10f,%.2f,%.2f,%u,%" PRIu64 ",%" PRIu64 "\n",
               i + 1, (i + 1) * settings.dt_ns, chest[i + lag], state.tumour_mm,
               settings.target_low_mm, settings.target_high_mm, beam,
               state.dose_inside_ns, state.dose_outside_ns);
    }
    bg_patient_destroy(patient);
    return fflush(stdout) == EOF ? EXIT_FAILURE : EXIT_SUCCESS;
}
