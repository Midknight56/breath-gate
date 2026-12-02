HOST_BINS += build/host/bg-timing-report
HOST_SHELL_TESTS += src/console/timing_t7.sh
QNX_BINS += build/qnx/bg-timing-report

build/host/bg-timing-report: src/console/timing_report.c include/bg_msgs.h | build/host
	$(HOST_CC) $(CPPFLAGS) $(CFLAGS) $< -o $@

build/qnx/bg-timing-report: src/console/timing_report.c include/bg_msgs.h | build/qnx
	$(QNX_CC) $(CPPFLAGS) $(CFLAGS) $< -o $@
