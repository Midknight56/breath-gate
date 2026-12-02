#include "predictor.h"

#include <math.h>

#define NS_PER_MS UINT64_C(1000000)
#define MAX_SAMPLE_GAP_NS (100 * NS_PER_MS)

bool bg_predictor_init(bg_predictor_t *predictor, unsigned history, uint32_t delay_ms)
{
    if (history < 2 || history > BG_PREDICTOR_MAX_HISTORY || delay_ms == 0)
        return false;
    *predictor = (bg_predictor_t){ .history = history, .delay_ms = delay_ms };
    return true;
}

static double forecast(const bg_predictor_t *predictor, uint64_t capture_ns)
{
    double sum_time = 0, sum_position = 0, sum_time_squared = 0, sum_product = 0;
    for (unsigned i = 0; i < predictor->history; ++i) {
        const bg_sample_t *sample = &predictor->samples[i];
        double time_ms = -(double)(capture_ns - sample->capture_ns) / NS_PER_MS;
        double position = sample->value_mm;
        sum_time += time_ms;
        sum_position += position;
        sum_time_squared += time_ms * time_ms;
        sum_product += time_ms * position;
    }
    double count = predictor->history;
    double mean_time = sum_time / count, mean_position = sum_position / count;
    double slope = (sum_product - sum_time * mean_position) /
                   (sum_time_squared - sum_time * mean_time);
    return mean_position + slope * (predictor->delay_ms - mean_time);
}

bool bg_predictor_sample(bg_predictor_t *predictor, const bg_sample_t *sample,
                         uint64_t made_ns, bg_prediction_t *prediction)
{
    if (sample->header.type != BG_MSG_SAMPLE || sample->header.version != BG_WIRE_VERSION ||
        sample->header.reserved || sample->quality != BG_QUALITY_GOOD ||
        !isfinite(sample->value_mm) || sample->capture_ns > made_ns ||
        made_ns - sample->capture_ns >= predictor->delay_ms * NS_PER_MS) {
        predictor->count = 0;
        return false;
    }
    if (predictor->count) {
        unsigned previous = (predictor->next + predictor->history - 1) % predictor->history;
        const bg_sample_t *last = &predictor->samples[previous];
        if (sample->capture_ns <= last->capture_ns)
            return false;
        if (sample->capture_ns - last->capture_ns > MAX_SAMPLE_GAP_NS ||
            sample->sequence != (uint32_t)(last->sequence + 1))
            predictor->count = 0;
    }
    predictor->samples[predictor->next] = *sample;
    predictor->next = (predictor->next + 1) % predictor->history;
    if (predictor->count < predictor->history)
        ++predictor->count;
    if (predictor->count < predictor->history)
        return false;

    double position = forecast(predictor, sample->capture_ns);
    if (!isfinite(position))
        return false;
    *prediction = (bg_prediction_t){
        .header = {BG_MSG_PREDICTION, BG_WIRE_VERSION, 0},
        .sequence = sample->sequence, .delay_ms = predictor->delay_ms,
        .made_ns = made_ns, .predicted_mm = position
    };
    return true;
}
