#!/usr/bin/env bash
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
# T9: the beam closes on time while busy loops run above the controller.
# Two busy loops run on the guest: one at the predictor's priority (15) and one at 45, above the
# controller (40) and below the beam device (50). A sender at 41 grants short permits and is then
# killed or stopped, 200 times. The shipped beam must close every permit within the bound in t3.c.
# Control: the same beam source built the old way (priority 10, a channel that runs at its client's
# priority, pulse at the timer setter's priority) must miss the bound under the same load.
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
make -s -C "$scratch" build/qnx/beam build/qnx/gate-core
flags=(-Vgcc_ntox86_64 -std=gnu11 -O2 -Wall -Wextra -Werror -Iinclude)
qcc "${flags[@]}" -DBG_PRIO_BEAM=10 -DBG_BEAM_T9_CONTROL src/beam/beam_main.c -o "$scratch/build/qnx/beam-prio10"
qcc "${flags[@]}" src/beam/t3.c -o "$scratch/build/qnx/beam-t3"

guest_up
guest_put "$scratch"/build/qnx/{beam,beam-prio10,beam-t3} src/beam/t9-load.sh /tmp
guest_run 'chmod 755 /tmp/beam /tmp/beam-prio10 /tmp/beam-t3'
guest_run 'mkdir -p /tmp/rc && chmod 755 /tmp/rc'
guest_put "$scratch"/build/qnx/{beam,gate-core} src/rc/breath-gate.rc /tmp/rc

run_load() {
    local beam=$1 mode=$2 journal=/tmp/t9-$1.csv
    guest_root "umask 022; rm -f $journal; BG_BEAM_JOURNAL=$journal /tmp/$beam </dev/null >/tmp/t9-$beam.out 2>&1 &" || return 1
    guest_run 'waitfor /dev/beam 10' || { guest_run "cat /tmp/t9-$beam.out"; return 1; }
    local status=0
    guest_run "on -p 44 sh /tmp/t9-load.sh $mode $journal" || status=$?
    guest_root "slay -f $beam >/dev/null 2>&1; true" || return 1
    sleep 1
    guest_run 'test ! -e /dev/beam' || { echo 'T9: beam remained after shutdown'; return 1; }
    return "$status"
}

status=0
run_load beam load || status=1
run_load beam-prio10 load-control || status=1
if [ "$status" -ne 0 ]; then
    echo 'T9 FAIL: a load arm did not give its expected result'
    exit "$status"
fi
# rc start: the start script launches the beam and the controller at their fixed priorities, and
# the beam reports that it dropped its abilities.
guest_root 'chmod 755 /tmp/rc/beam /tmp/rc/gate-core; BG_DIR=/tmp/rc BG_LOG_DIR=/tmp/rc sh /tmp/rc/breath-gate.rc'
sleep 2
guest_root 'pidin -p beam; pidin -p gate-core' > "$scratch/pidin.txt"
awk '$3 ~ /(beam|gate-core)$/ {sub(/.*\//, "", $3); print $3, $4}' "$scratch/pidin.txt" > "$scratch/prio.txt"
sed 's/^/T9 rc: /' "$scratch/prio.txt"
grep -qx 'beam 50f' "$scratch/prio.txt" && grep -qx 'gate-core 40f' "$scratch/prio.txt" || {
    cat "$scratch/pidin.txt"; echo 'T9: rc start did not give the beam 50 and the controller 40'; exit 1; }
guest_run 'cat /tmp/rc/beam.out' | grep -q 'beam: abilities dropped and locked; fork refused' || {
    echo 'T9: the beam did not report its dropped abilities'; exit 1; }
echo 'T9: beam abilities dropped and locked; fork refused'
echo 'T9 PASS: shipped beam closed every permit on time with a busy loop above the controller'
