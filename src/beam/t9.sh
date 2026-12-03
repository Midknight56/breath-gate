#!/usr/bin/env bash
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
# T9: the beam closes on time while busy loops run above the controller.
# Two busy loops run on the guest: one at the predictor's priority (15) and one at 45, above the
# controller (40) and below the beam device (50). A sender at 41 grants short permits and is then
# killed or stopped, 200 times. The shipped beam must close every permit within the 70 ms bound.
# Control: the same beam source built with its priority at 10 (the old setting) runs the same load;
# its result is printed, not required.
set -eo pipefail
cd "$(dirname "$0")/../.."
source "$HOME/qnx800/qnxsdp-env.sh" >/dev/null

export BG_GUEST_NAME=${1:-breath-gate-g2-9}
source tests/target/machine_pool.sh
source scripts/lib/guest.sh
scratch=$(mktemp -d)
trap 'guest_down; rm -r -- "$scratch"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

for path in Makefile src include sim tests; do ln -s "$PWD/$path" "$scratch/$path"; done
make -s -C "$scratch" build/qnx/beam
flags=(-Vgcc_ntox86_64 -std=gnu11 -O2 -Wall -Wextra -Werror -Iinclude)
qcc "${flags[@]}" -DBG_PRIO_BEAM=10 src/beam/beam_main.c -o "$scratch/build/qnx/beam-prio10"
qcc "${flags[@]}" src/beam/t3.c -o "$scratch/build/qnx/beam-t3"

guest_up
guest_put "$scratch"/build/qnx/{beam,beam-prio10,beam-t3} src/beam/t9-load.sh /tmp
guest_run 'chmod 755 /tmp/beam /tmp/beam-prio10 /tmp/beam-t3'

run_load() {
    local beam=$1 mode=$2 journal=/tmp/t9-$1.csv
    guest_root "umask 022; rm -f $journal; BG_BEAM_JOURNAL=$journal /tmp/$beam </dev/null >/tmp/t9-$beam.out 2>&1 &"
    guest_run 'waitfor /dev/beam 10'
    guest_run "on -p 44 sh /tmp/t9-load.sh $mode $journal" || return 1
    guest_root "slay -f $beam >/dev/null 2>&1; true"
    sleep 1
}

run_load beam load
run_load beam-prio10 load-control || echo 'T9 control: the beam built at priority 10 did not finish the run'
echo 'T9 PASS: shipped beam closed every permit on time with a busy loop above the controller'
