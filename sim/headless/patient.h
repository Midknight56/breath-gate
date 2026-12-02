#ifndef BG_PATIENT_H
#define BG_PATIENT_H

#include "bg_msgs.h"

typedef struct bg_patient bg_patient_t;

typedef struct {
    uint64_t seed;
    uint64_t dt_ns;
    uint32_t lag_steps;
    double chest_to_tumour_scale;
    bg_mm_t target_low_mm;
    bg_mm_t target_high_mm;
} bg_patient_settings_t;

typedef struct {
    bg_mm_t tumour_mm;
    uint64_t steps;
    uint64_t dose_inside_ns;
    uint64_t dose_outside_ns;
} bg_patient_state_t;

/* Copy settings. Return NULL on invalid settings or allocation failure. */
bg_patient_t *bg_patient_init(const bg_patient_settings_t *settings);
void bg_patient_destroy(bg_patient_t *patient);
/* Advance one dt. An enabled step credits exactly dt to one dose counter.
 * Use the tumour position at the end of the step. Both target edges count. */
void bg_patient_step(bg_patient_t *patient, bg_mm_t chest_mm, uint32_t beam_on);
bg_patient_state_t bg_patient_state(const bg_patient_t *patient);
#endif
