#include "predictor.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NS_PER_MS UINT64_C(1000000)
#define MAX_SAMPLE_GAP_NS (100 * NS_PER_MS)

bool bg_predictor_init(bg_predictor_t *predictor, unsigned history, uint32_t delay_ms)
{
    if (history < 2 || history > BG_PREDICTOR_MAX_HISTORY || delay_ms == 0)
        return false;
    *predictor = (bg_predictor_t){ .history = history, .delay_ms = delay_ms };
    return true;
}

/* Read one bounded, whitespace separated token without accepting a truncated token. */
static bool read_token(FILE *file, char *token, size_t capacity)
{
    int ch;
    do {
        ch = fgetc(file);
    } while (isspace(ch));

    size_t length = 0;
    while (ch != EOF && !isspace(ch)) {
        if (!ch || length == capacity - 1)
            return false;
        token[length++] = (char)ch;
        ch = fgetc(file);
    }
    token[length] = '\0';
    return length != 0;
}

static bool read_uint(FILE *file, uint32_t *value)
{
    char token[16];
    if (!read_token(file, token, sizeof(token)) ||
        token[strspn(token, "0123456789")] != '\0')
        return false;
    unsigned long long number = strtoull(token, NULL, 10);
    if (number > UINT32_MAX)
        return false;
    *value = (uint32_t)number;
    return true;
}

static bool read_model(FILE *file, bg_predictor_t *model)
{
    char version[32], kind[16];
    uint32_t delay, history;
    if (!read_token(file, version, sizeof(version)) || !read_uint(file, &delay))
        return false;
    bool linear = strcmp(version, "BG_PREDICTOR_0.2") == 0;
    if (linear) {
        if (!read_token(file, kind, sizeof(kind)) || strcmp(kind, "linear") != 0 ||
            !read_uint(file, &history) || history != BG_PREDICTOR_LINEAR_LAGS)
            return false;
    } else if (strcmp(version, "BG_PREDICTOR_0.1") != 0 ||
               !read_uint(file, &history) || history < 8) {
        return false;
    }
    if (!bg_predictor_init(model, history, delay))
        return false;
    model->linear = linear;
    if (linear) {
        for (unsigned i = 0; i < history; ++i) {
            char token[64], *end;
            if (!read_token(file, token, sizeof(token)))
                return false;
            double weight = strtod(token, &end);
            if (end == token || *end || !isfinite(weight))
                return false;
            model->weights[i] = weight;
        }
    }
    char extra;
    return fscanf(file, " %c", &extra) == EOF && feof(file) && !ferror(file);
}

bool bg_predictor_load_model(bg_predictor_t *predictor, const char *path)
{
    FILE *file = fopen(path, "r");
    if (!file)
        return false;
    bg_predictor_t model;
    bool valid = read_model(file, &model);
    if (fclose(file) != 0 || !valid)
        return false;
    *predictor = model;
    return true;
}

static double linear_forecast(const bg_predictor_t *predictor, double latest)
{
    double change = 0;
    /* The next slot holds the oldest reading when the buffer is full. */
    for (unsigned i = 0; i < BG_PREDICTOR_LINEAR_LAGS; ++i) {
        unsigned index = (predictor->next + i) % BG_PREDICTOR_LINEAR_LAGS;
        change += (predictor->samples[index].value_mm - latest) * predictor->weights[i];
    }
    return latest + change;
}

static double straight_line_forecast(const bg_predictor_t *predictor, uint64_t capture_ns)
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

    double position = predictor->linear ? linear_forecast(predictor, sample->value_mm)
                                        : straight_line_forecast(predictor, sample->capture_ns);
    if (!isfinite(position))
        return false;
    *prediction = (bg_prediction_t){
        .header = {BG_MSG_PREDICTION, BG_WIRE_VERSION, 0},
        .sequence = sample->sequence, .delay_ms = predictor->delay_ms,
        .made_ns = made_ns, .predicted_mm = position
    };
    return true;
}
