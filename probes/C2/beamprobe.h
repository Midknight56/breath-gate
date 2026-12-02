#ifndef BEAMPROBE_H
#define BEAMPROBE_H

#include <devctl.h>
#include <stdint.h>

#define BEAM_DEVICE "/dev/beamprobe"
#define PERMIT_MS 20
#define RENEW_MS 10
#define TIMER_MS 10
#define NS_PER_MS INT64_C(1000000)

struct beam_state {
    uint64_t permits;
    uint64_t expired_permit;
    int64_t last_permit_ns;
    int64_t off_ns;
    uint32_t enabled;
};

#define BEAM_PERMIT __DIOT(_DCMD_MISC, 1, uint32_t)
#define BEAM_STATE __DIOF(_DCMD_MISC, 2, struct beam_state)

#endif
