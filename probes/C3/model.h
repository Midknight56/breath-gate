#ifndef C3_MODEL_H
#define C3_MODEL_H

#include <stdint.h>

enum { STEPS_PER_SECOND = 66, LAG_STEPS = 8 };

typedef struct {
    uint32_t noise;
    unsigned tick;
    double history[LAG_STEPS];
    double chest;
    double tumour;
    unsigned beam;
    unsigned inside;
    unsigned outside;
} Patient;

void patient_step(Patient *patient);
uint64_t patient_hash(const Patient *patient);

#endif
