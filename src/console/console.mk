QNX_BINS += build/qnx/bg-console

build/qnx/bg-console: src/console/server.c include/bg_msgs.h | build/qnx
	$(QNX_CC) $(CPPFLAGS) $(CFLAGS) $< -o $@ -lsocket -lm
