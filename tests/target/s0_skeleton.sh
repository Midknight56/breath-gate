#!/usr/bin/env bash
# The guest half runs under the stock image's sh.
if [ "${1:-}" = --inside ]; then
    set -eu
    cd /tmp
    waitfor /dev/beam 10 || { cat /tmp/beam.out; exit 1; }
    initial=$(cat /dev/beam)
    [ "$initial" = OFF ] || { echo "Expected OFF at startup, got $initial"; exit 1; }
    ./gate-core </dev/null >gate.out 2>&1 &
    gate_pid=$!
    trap 'kill "$gate_pid" 2>/dev/null || true' EXIT
    waitfor /dev/name/local/breath-gate 10 || { cat gate.out; exit 1; }
    ./tracker-in 2 || { cat gate.out; exit 1; }
    fresh=$(cat /dev/beam)
    sleep 1
    expired=$(cat /dev/beam)
    printf 'One sample: startup %s, fresh %s, expired %s\n' "$initial" "$fresh" "$expired"
    [ "$fresh" = ON ] && [ "$expired" = OFF ]
    exit $?
fi

set -eu
cd "$(dirname "$0")/../.."
for program in tracker-in gate-core beam; do
    if [ ! -x "build/qnx/$program" ]; then
        echo "Missing foundation program: build/qnx/$program"
        exit 1
    fi
done
source scripts/lib/guest.sh
trap guest_down EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
guest_up
guest_put build/qnx/{beam,gate-core,tracker-in} tests/target/s0_skeleton.sh /tmp
guest_run 'chmod 755 /tmp/beam /tmp/gate-core /tmp/tracker-in'
guest_root '/tmp/beam </dev/null >/tmp/beam.out 2>&1 &'
guest_run 'sh /tmp/s0_skeleton.sh --inside'
