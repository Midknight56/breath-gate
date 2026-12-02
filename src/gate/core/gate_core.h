#ifndef BG_GATE_CORE_H
#define BG_GATE_CORE_H

#include "bg_msgs.h"

typedef struct bg_gate bg_gate_t;
typedef uint64_t (*bg_now_ns_fn)(void *context);

typedef struct {
    uint32_t mode;
    bg_mm_t low_mm;
    bg_mm_t high_mm;
    uint32_t phase_start_ppm;
    uint32_t phase_end_ppm;
    uint32_t max_sample_age_ms;
    uint32_t max_prediction_age_ms;
    uint32_t prediction_required;
    bg_mm_t max_jump_mm;
    bg_mm_t max_baseline_drift_mm;
    uint32_t min_breath_period_ms;
    uint32_t max_breath_period_ms;
} bg_gate_settings_t;

typedef struct {
    uint32_t allow;
    uint32_t hold_reason;
} bg_decision_t;

/* Copy settings. Borrow the monotonic clock context until destroy.
 * Return NULL on invalid settings or allocation failure. One caller at a time.
 * The amplitude band also bounds any prediction, in either mode.
 * Phase uses the last complete period between confirmed troughs.
 * The first confirmed trough sets the baseline for this gate instance. */
bg_gate_t *bg_gate_init(const bg_gate_settings_t *settings, bg_now_ns_fn now_ns,
                        void *clock_context);
void bg_gate_destroy(bg_gate_t *gate);
void bg_gate_sample(bg_gate_t *gate, const bg_sample_t *sample);
void bg_gate_prediction(bg_gate_t *gate, const bg_prediction_t *prediction);
/* Consult the clock on reads too, so an idle input can become stale. */
bg_decision_t bg_gate_decision(bg_gate_t *gate);
/* Samples include every submission. Accepted and held split samples by their
 * decision on arrival. Stale counts entries into the stale hold after startup.
 * Predictions count every submission. Transitions count changes in allow.
 * Permits remain zero here since only the caller sends them.
 * Read the decision first to include any changes caused by the clock. */
bg_counters_t bg_gate_counters(const bg_gate_t *gate);
/* Read the newest accepted position and capture time. Both are zero until a sample
 * passes input checks. A beam hold or a rejected input does not erase it. */
void bg_gate_last_sample(const bg_gate_t *gate, bg_mm_t *value_mm, uint64_t *capture_ns);
#endif
