HOST_TESTS += build/host/test_t6
QNX_BINS += build/qnx/breath-predictor

build/host/test_t6: build/host/test_t6.o build/host/predictor.o build/host/gate_core.o build/host/patient.o
	$(HOST_CC) $(LDFLAGS) $^ $(LDLIBS) -lm -o $@

build/host/equal_duty: build/host/equal_duty.o build/host/predictor.o build/host/gate_core.o build/host/patient.o
	$(HOST_CC) $(LDFLAGS) $^ $(LDLIBS) -lm -o $@

build/host/equal_duty.o: tests/target/equal_duty.c | build/host
	$(HOST_CC) $(CPPFLAGS) $(CFLAGS) -Isrc/predictor -c $< -o $@

build/host/test_t6.o build/host/predictor.o: build/host/%.o: src/predictor/%.c | build/host
	$(HOST_CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

build/qnx/breath-predictor: build/qnx/predictor_main.o build/qnx/predictor.o
	$(QNX_CC) $(LDFLAGS) $^ $(LDLIBS) -lm -o $@

build/qnx/predictor-check: build/qnx/test_guest.o
	$(QNX_CC) $(LDFLAGS) $^ $(LDLIBS) -lm -o $@

build/qnx/predictor_main.o build/qnx/predictor.o build/qnx/test_guest.o: build/qnx/%.o: src/predictor/%.c | build/qnx
	$(QNX_CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
