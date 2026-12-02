#include "test.h"
#include "bg_msgs.h"
#include "bg_trace.h"
#include "gate_core.h"
#include "patient.h"
#include <stddef.h>

int main(void)
{
    BG_CHECK(sizeof(bg_sample_t) == 32);
    BG_CHECK(sizeof(bg_prediction_t) == 32);
    BG_CHECK(sizeof(bg_permit_t) == 16);
    BG_CHECK(sizeof(bg_state_t) == 120);
    BG_CHECK(offsetof(bg_state_t, last_capture_ns) == 112);
    BG_CHECK(offsetof(bg_sample_t, header) == 0);
    BG_CHECK(offsetof(bg_prediction_t, made_ns) == 16);
    BG_CHECK(BG_MSG_SAMPLE != BG_MSG_PREDICTION);
    BG_CHECK(BG_HOLD_NONE == 0 && BG_HOLD_OPERATOR == 8);
    return bg_test_result();
}
