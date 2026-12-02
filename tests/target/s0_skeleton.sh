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
if [ -z "${QNX_HOST:-}" ]; then
    source "$HOME/qnx800/qnxsdp-env.sh"
fi
scratch=$(mktemp -d)
source scripts/lib/guest.sh
trap 'guest_down; rm -r -- "$scratch"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
for path in Makefile src include sim tests; do ln -s "$PWD/$path" "$scratch/$path"; done
make -s -C "$scratch" build/qnx/{beam,gate-core,tracker-in}
deadline=$((SECONDS + 3600))
until guest_up >"$scratch/guest.log" 2>&1; do
    if ! grep -Fq 'limit reached: 10 machines are up' "$scratch/guest.log" ||
       ((SECONDS >= deadline)); then
        cat "$scratch/guest.log" >&2
        exit 1
    fi
    sleep 30
done
guest_put "$scratch"/build/qnx/{beam,gate-core,tracker-in} tests/target/s0_skeleton.sh /tmp
guest_run 'chmod 755 /tmp/beam /tmp/gate-core /tmp/tracker-in'
guest_root 'BG_BEAM_JOURNAL=/tmp/s0-beam-journal.csv /tmp/beam </dev/null >/tmp/beam.out 2>&1 &'
guest_run 'sh /tmp/s0_skeleton.sh --inside'
