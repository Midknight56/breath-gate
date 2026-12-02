HOST_TESTS += build/host/test_t1

.PHONY: test-t1
test-t1: build/host/test_t1
	$<

build/host/test_t1: build/host/test_t1.o build/host/gate_core.o
	$(HOST_CC) $(LDFLAGS) $(filter %.o,$^) $(LDLIBS) -o $@

build/host/test_t1.o build/host/gate_core.o: build/host/%.o: src/gate/core/%.c | build/host
	$(HOST_CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
