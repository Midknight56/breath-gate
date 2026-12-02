#ifndef BEAM_STATUS_H
#define BEAM_STATUS_H

#include <devctl.h>
#include <stdint.h>

/* Read only record of the simulated output and its last automatic hold. */
typedef struct {
    uint64_t number;
    uint64_t granted_ns;
    uint64_t expired_ns;
    uint32_t enabled;
    uint32_t reserved;
} beam_status_t;

#define BEAM_DCMD_STATUS __DIOF(_DCMD_MISC, 0x43, beam_status_t)

#endif
