#ifndef BG_MSGS_H
#define BG_MSGS_H

#include <float.h>
#include <stdint.h>

#define BG_GATE_NAME "breath-gate"
#define BG_BEAM_PATH "/dev/beam"
#define BG_WIRE_VERSION 0x0001u /* 0.1: high byte major, low byte minor */
#define BG_QUALITY_GOOD 1u
#define BG_PERMIT_MAX_MS 250u

/* Fixed priorities (QNX scheduling, higher runs first). The beam's expiry must never wait behind
 * the controller, and the controller must never wait behind the predictor or the console. All are
 * below 64, the range an unprivileged process may use. */
#ifndef BG_PRIO_BEAM /* T9 builds a control copy with the old behaviour (BG_BEAM_T9_CONTROL, priority 10) */
#define BG_PRIO_BEAM 50      /* beam device thread and its expiry pulse */
#endif
#define BG_PRIO_GATE 40      /* controller */
#define BG_PRIO_TRACKER 40   /* sensor input: QNX runs the controller at the sender's priority while it handles a reading */
#define BG_PRIO_PREDICTOR 15 /* advisory, never on the safety path */
#define BG_PRIO_CONSOLE 10   /* therapist pages */

/* Local x86_64 messages. Positions are IEEE 754 binary64 millimetres. */
typedef double bg_mm_t;
_Static_assert(sizeof(bg_mm_t) == 8 && DBL_MANT_DIG == 53 && DBL_MAX_EXP == 1024,
               "64 bit positions required");

enum bg_message_type {
    BG_MSG_SAMPLE = 0x4200, BG_MSG_PREDICTION, BG_MSG_PERMIT, BG_MSG_STATE
};

enum bg_hold_reason {
    BG_HOLD_NONE, BG_HOLD_STALE_SAMPLE, BG_HOLD_OUT_OF_WINDOW,
    BG_HOLD_COUGH_OR_JUMP, BG_HOLD_IRREGULAR_BREATH, BG_HOLD_BASELINE_DRIFT,
    BG_HOLD_PREDICTOR_DISAGREES, BG_HOLD_PROCESS_LOST, BG_HOLD_OPERATOR
};

enum bg_mode { BG_MODE_AMPLITUDE = 0, BG_MODE_PHASE = 1 };

typedef struct {
    uint16_t type;
    uint16_t version;
    uint32_t reserved;
} bg_header_t;

typedef struct {
    bg_header_t header;
    uint32_t sequence;
    uint32_t quality;
    uint64_t capture_ns;
    bg_mm_t value_mm;
} bg_sample_t;

typedef struct {
    bg_header_t header;
    uint32_t sequence;
    uint32_t delay_ms;
    uint64_t made_ns;
    bg_mm_t predicted_mm;
} bg_prediction_t;

/* Device command identifies this payload. Zero lifetime revokes a permit. */
typedef struct {
    uint64_t number;
    uint32_t valid_ms;
    uint32_t reason;
} bg_permit_t;

#ifdef __QNXNTO__
#include <devctl.h>
#define BG_DCMD_PERMIT __DIOT(_DCMD_MISC, 0x42, bg_permit_t)
#endif

typedef struct {
    uint64_t samples;
    uint64_t accepted;
    uint64_t held;
    uint64_t stale;
    uint64_t predictions;
    uint64_t permits;
    uint64_t transitions;
} bg_counters_t;

/* STATE request: bg_header_t only. Reply: this snapshot. */
typedef struct {
    bg_header_t header;
    bg_mm_t low_mm;
    bg_mm_t high_mm;
    uint32_t phase_start_ppm;
    uint32_t phase_end_ppm;
    uint32_t mode;
    uint32_t beam_on;
    uint32_t hold_reason;
    uint32_t duty_ppm;
    bg_counters_t counters;
    /* Newest accepted sample, for the breathing trace. Zero capture time: none yet. */
    bg_mm_t last_sample_mm;
    uint64_t last_capture_ns;
} bg_state_t;

_Static_assert(sizeof(bg_header_t) == 8 && sizeof(bg_sample_t) == 32 &&
               sizeof(bg_prediction_t) == 32 && sizeof(bg_permit_t) == 16 &&
               sizeof(bg_state_t) == 120, "message layout changed");
#endif
