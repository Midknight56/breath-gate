QNX_BINS += build/qnx/gate-core

build/qnx/gate-core: src/gate/qnx/gate_main.c src/gate/core/gate_core.c src/gate/core/gate_core.h src/beam/beam_status.h include/bg_msgs.h | build/qnx
	$(QNX_CC) $(CPPFLAGS) $(CFLAGS) -Isrc/beam $(filter %.c,$^) -o $@ -lm

build/qnx/gate-core build/qnx/gate-core-test: src/gate/qnx/t4_clock.h

build/qnx/gate-core-test: src/gate/qnx/gate_main.c src/gate/core/gate_core.c src/gate/core/gate_core.h src/beam/beam_status.h include/bg_msgs.h | build/qnx
	$(QNX_CC) $(CPPFLAGS) $(CFLAGS) -DBG_ENABLE_TEST_CLOCK -Isrc/beam $(filter %.c,$^) -o $@ -lm
