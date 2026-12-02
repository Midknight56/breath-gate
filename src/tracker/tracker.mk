QNX_BINS += build/qnx/tracker-in
HOST_SHELL_TESTS += src/tracker/test_host.sh

tracker_headers := src/tracker/trace.h include/bg_trace.h include/bg_msgs.h

build/qnx/tracker-in: src/tracker/tracker_main.c src/tracker/trace.c $(tracker_headers) | build/qnx
	$(QNX_CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) -o $@ -lm

build/qnx/tracker-check: src/tracker/test_receiver.c src/tracker/trace.c $(tracker_headers) | build/qnx
	$(QNX_CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) -o $@ -lm
