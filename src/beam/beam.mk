QNX_BINS += build/qnx/beam

build/qnx/beam: src/beam/beam_main.c include/bg_msgs.h | build/qnx
	$(QNX_CC) $(CPPFLAGS) $(CFLAGS) $< -o $@
