QNX_BINS += build/qnx/tracker-in

build/qnx/tracker-in: src/tracker/tracker_main.c include/bg_msgs.h | build/qnx
	$(QNX_CC) $(CPPFLAGS) $(CFLAGS) $< -o $@ -lm
