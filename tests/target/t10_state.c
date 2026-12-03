/* Read the gate clock and counters after the tracker has sent the trace. */
#include "bg_msgs.h"

#include <inttypes.h>
#include <stdio.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>

int main(void)
{
    int gate = name_open(BG_GATE_NAME, 0);
    if (gate == -1) {
        perror("open gate state");
        return 1;
    }
    const bg_header_t request = {BG_MSG_STATE, BG_WIRE_VERSION, 0};
    bg_state_t state = {0};
    int status = MsgSend(gate, &request, sizeof(request), &state, sizeof(state));
    name_close(gate);
    if (status || state.header.type != BG_MSG_STATE ||
        state.header.version != BG_WIRE_VERSION || state.header.reserved ||
        state.mode != BG_MODE_AMPLITUDE) {
        fputs("Could not read gate amplitude state\n", stderr);
        return 1;
    }
    printf("%" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %.17g %.17g %.17g %u\n",
           state.counters.samples, state.counters.predictions, state.counters.permits,
           state.last_capture_ns, state.last_sample_mm, state.low_mm, state.high_mm,
           state.beam_on);
    return 0;
}
