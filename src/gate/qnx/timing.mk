QNX_BINS += build/qnx/bg-timing-trace

build/qnx/bg-timing-trace: src/gate/qnx/timing_trace.c include/bg_msgs.h | build/qnx
	$(QNX_CC) $(CPPFLAGS) $(CFLAGS) $< -o $@
