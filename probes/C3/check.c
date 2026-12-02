#define _POSIX_C_SOURCE 200809L
#include "model.h"

#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <time.h>

enum { TRACE_STEPS = 60 * STEPS_PER_SECOND, TRACES = 1000 };

static Patient trace(uint32_t seed, uint64_t hashes[TRACE_STEPS])
{
    Patient patient = {.noise = seed};
    double chest[TRACE_STEPS];

    for (unsigned i = 0; i < TRACE_STEPS; ++i) {
        unsigned inside = patient.inside;
        unsigned outside = patient.outside;
        patient_step(&patient);
        chest[i] = patient.chest;
        assert(patient.tick == i + 1);
        assert(patient.tumour == (i < LAG_STEPS ? 0.0 : 0.8 * chest[i - LAG_STEPS]));
        assert(patient.beam == (patient.chest >= -1.0 && patient.chest <= 1.0));
        unsigned hit = patient.tumour >= -1.0 && patient.tumour <= 1.0;
        assert(patient.inside == inside + (patient.beam && hit));
        assert(patient.outside == outside + (patient.beam && !hit));
        hashes[i] = patient_hash(&patient);
    }
    return patient;
}

static double seconds_between(struct timespec start, struct timespec end)
{
    return (double)(end.tv_sec - start.tv_sec) +
           (double)(end.tv_nsec - start.tv_nsec) / 1e9;
}

int main(void)
{
    uint64_t first[TRACE_STEPS], repeat[TRACE_STEPS], second[TRACE_STEPS];
    Patient a = trace(123, first);
    Patient b = trace(123, repeat);
    Patient c = trace(456, second);
    unsigned changed = 0;

    assert(a.inside == b.inside && a.outside == b.outside);
    assert(a.inside != c.inside || a.outside != c.outside);
    assert(a.inside > 0 && a.outside > 0 && a.inside + a.outside < TRACE_STEPS);
    for (unsigned i = 0; i < TRACE_STEPS; ++i) {
        assert(first[i] == repeat[i]);
        changed += first[i] != second[i];
    }
    assert(changed > 0);
    printf("PASS: %d matching step hashes, %u changed with seed 456\n", TRACE_STEPS, changed);
    printf("Dose inside/outside: seed 123 %u/%u, repeat %u/%u, seed 456 %u/%u\n",
           a.inside, a.outside, b.inside, b.outside, c.inside, c.outside);

    struct timespec start, end;
    uint64_t checksum = 0;
    assert(clock_gettime(CLOCK_MONOTONIC, &start) == 0);
    for (uint32_t seed = 1; seed <= TRACES; ++seed) {
        Patient patient = {.noise = seed};
        for (unsigned i = 0; i < TRACE_STEPS; ++i) {
            patient_step(&patient);
            checksum += patient_hash(&patient);
        }
    }
    assert(clock_gettime(CLOCK_MONOTONIC, &end) == 0);
    double elapsed = seconds_between(start, end);
    assert(elapsed > 0.0);
    printf("Host: %d traces, %d steps, %.6f s, %.0f steps/s, checksum %" PRIu64 "\n",
           TRACES, TRACES * TRACE_STEPS, elapsed, TRACES * TRACE_STEPS / elapsed, checksum);
}
