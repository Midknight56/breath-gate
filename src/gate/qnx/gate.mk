QNX_BINS += build/qnx/gate-core

build/qnx/gate-core: src/gate/qnx/gate_main.c include/bg_msgs.h | build/qnx
	$(QNX_CC) $(CPPFLAGS) $(CFLAGS) $< -o $@
