#include "gate_core.h"
#include "trace.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t clock_ns(void *context)
{
    return *(const uint64_t *)context;
}

int main(int argc, char **argv)
{
    if (argc != 6)
        return EXIT_FAILURE;
    FILE *input = fopen(argv[1], "r");
    tracker_trace_t trace;
    if (!input || tracker_trace_read(input, &trace) != 0) {
        fprintf(stderr, "Full replay could not read %s\n", argv[1]);
        return EXIT_FAILURE;
    }
    fclose(input);
    if (strcmp(trace.header.source, "RespDB") || strcmp(trace.header.signal, argv[2]) ||
        strcmp(trace.header.patient, argv[3]) || trace.header.rate_hz != atoi(argv[4]) ||
        trace.count != strtoull(argv[5], NULL, 10)) {
        fprintf(stderr, "Full replay found a manifest mismatch for %s\n", argv[1]);
        return EXIT_FAILURE;
    }

    const bg_gate_settings_t settings = {
        .mode = BG_MODE_AMPLITUDE, .low_mm = -3, .high_mm = 3,
        .max_sample_age_ms = 100, .max_prediction_age_ms = 100,
        .max_jump_mm = 5, .max_baseline_drift_mm = 4,
        .min_breath_period_ms = 500, .max_breath_period_ms = 10000
    };
    uint64_t now = 0, in_window = 0, open_inside = 0, open_outside = 0;
    bg_gate_t *gate = bg_gate_init(&settings, clock_ns, &now);
    if (!gate)
        return EXIT_FAILURE;
    for (size_t index = 0; index < trace.count; ++index) {
        now = tracker_offset_ns(index, trace.header.rate_hz);
        double position = trace.values[index];
        bg_sample_t sample = {
            .header = {BG_MSG_SAMPLE, BG_WIRE_VERSION, 0},
            .sequence = (uint32_t)(index + 1), .quality = BG_QUALITY_GOOD,
            .capture_ns = now, .value_mm = position
        };
        bg_gate_sample(gate, &sample);
        bool allowed = bg_gate_decision(gate).allow;
        bool inside = position >= settings.low_mm && position <= settings.high_mm;
        in_window += inside;
        open_inside += allowed && inside;
        open_outside += allowed && !inside;
    }
    printf("%zu %" PRIu64 " %" PRIu64 " %" PRIu64 "\n",
           trace.count, in_window, open_inside, open_outside);
    bg_gate_destroy(gate);
    tracker_trace_free(&trace);
    return EXIT_SUCCESS;
}
