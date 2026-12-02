#ifndef BG_PREDICTOR_H
#define BG_PREDICTOR_H

#include "bg_msgs.h"
#include <stdbool.h>

#define BG_PREDICTOR_NAME "breath-predictor"
#define BG_PREDICTOR_MAX_HISTORY 32u

typedef struct {
    bg_sample_t samples[BG_PREDICTOR_MAX_HISTORY];
    unsigned history;
    uint32_t delay_ms;
    unsigned next;
    unsigned count;
} bg_predictor_t;

bool bg_predictor_init(bg_predictor_t *predictor, unsigned history, uint32_t delay_ms);

/* Feed samples from one stream. Return true when a new proposal is ready.
 * Time made and capture time must use the same monotonic clock. */
bool bg_predictor_sample(bg_predictor_t *predictor, const bg_sample_t *sample,
                         uint64_t made_ns, bg_prediction_t *prediction);

#endif
