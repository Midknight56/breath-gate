#include "model.h"

#include <math.h>
#include <string.h>

enum { BREATH_STEPS = 4 * STEPS_PER_SECOND };

static unsigned controller_beam(double chest)
{
    return chest >= -1.0 && chest <= 1.0;
}

void patient_step(Patient *patient)
{
    const double turn = 6.28318530717958647692;
    unsigned slot = patient->tick % LAG_STEPS;
    double phase = turn * (patient->tick % BREATH_STEPS) / BREATH_STEPS;

    patient->noise = patient->noise * UINT32_C(1664525) + UINT32_C(1013904223);
    double noise = (double)(patient->noise >> 8) / 16777216.0 - 0.5;
    patient->chest = 2.0 * sin(phase) + 0.5 * noise;
    patient->tumour = 0.8 * patient->history[slot];
    patient->history[slot] = patient->chest;

    patient->beam = controller_beam(patient->chest);
    if (patient->beam) {
        if (fabs(patient->tumour) <= 1.0)
            ++patient->inside;
        else
            ++patient->outside;
    }
    ++patient->tick;
}

static uint64_t hash_word(uint64_t hash, uint64_t word)
{
    for (unsigned byte = 0; byte < 8; ++byte) {
        hash ^= word & UINT64_C(255);
        hash *= UINT64_C(1099511628211);
        word >>= 8;
    }
    return hash;
}

static uint64_t hash_double(uint64_t hash, double value)
{
    uint64_t bits;
    _Static_assert(sizeof(bits) == sizeof(value), "requires 64 bit double");
    memcpy(&bits, &value, sizeof(bits));
    return hash_word(hash, bits);
}

uint64_t patient_hash(const Patient *patient)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    hash = hash_word(hash, patient->noise);
    hash = hash_word(hash, patient->tick);
    for (unsigned i = 0; i < LAG_STEPS; ++i)
        hash = hash_double(hash, patient->history[i]);
    hash = hash_double(hash, patient->chest);
    hash = hash_double(hash, patient->tumour);
    hash = hash_word(hash, patient->beam);
    hash = hash_word(hash, patient->inside);
    return hash_word(hash, patient->outside);
}
