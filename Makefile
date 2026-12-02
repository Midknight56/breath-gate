# Package fragments append their own outputs and rules.
.DEFAULT_GOAL := host
HOST_CC := gcc
QNX_CC := qcc -Vgcc_ntox86_64
CPPFLAGS += -Iinclude -Isrc/gate/core -Isim/headless -Itests/host
CFLAGS += -std=gnu11 -O2 -Wall -Wextra -Werror -MMD -MP
HOST_TESTS := $(patsubst tests/host/%.c,build/host/%,$(wildcard tests/host/test_*.c))
HOST_SHELL_TESTS := $(wildcard tests/host/test_*.sh)
HOST_BINS :=
QNX_BINS :=

include $(wildcard src/*/*.mk src/*/*/*.mk sim/*/*.mk)

.PHONY: host qnx test
host: $(HOST_BINS) $(HOST_TESTS)
qnx: $(QNX_BINS)
test: host
	@set -e; for test in $(HOST_TESTS); do echo "$$test"; "$$test"; done
	@set -e; for test in $(HOST_SHELL_TESTS); do bash "$$test"; done

build/host/%: tests/host/%.c | build/host
	$(HOST_CC) $(CPPFLAGS) $(CFLAGS) $< -o $@

build/host build/qnx:
	mkdir -p $@

-include $(wildcard build/host/*.d build/qnx/*.d)
