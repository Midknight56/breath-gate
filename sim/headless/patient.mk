HOST_TESTS += build/host/test_t2

build/host/patient.o: sim/headless/patient.c | build/host
	$(HOST_CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

build/host/test_t2.o: sim/headless/test_t2.c | build/host
	$(HOST_CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

build/host/test_t2: build/host/test_t2.o build/host/patient.o
	$(HOST_CC) $(LDFLAGS) $^ $(LDLIBS) -lm -o $@
