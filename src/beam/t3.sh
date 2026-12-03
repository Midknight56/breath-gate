#!/usr/bin/env bash
set -eo pipefail
cd "$(dirname "$0")/../.."
source "$HOME/qnx800/qnxsdp-env.sh"

export BG_GUEST_NAME=${1:-breath-gate-g2-1}
source tests/target/machine_pool.sh
source scripts/lib/guest.sh
scratch=$(mktemp -d)
trap 'guest_down; rm -r -- "$scratch"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

for path in Makefile src include sim tests; do ln -s "$PWD/$path" "$scratch/$path"; done
make -C "$scratch" build/qnx/beam
qcc -Vgcc_ntox86_64 -std=gnu11 -O2 -Wall -Wextra -Werror \
    -Iinclude src/beam/t3.c -o "$scratch/build/qnx/beam-t3"
if [[ ${2:-} == --with-s0 ]]; then
    make -C "$scratch" build/qnx/{gate-core,tracker-in}
fi

guest_up
guest_put "$scratch"/build/qnx/{beam,beam-t3} /tmp
guest_run 'chmod 755 /tmp/beam /tmp/beam-t3'
guest_root 'umask 022; BG_BEAM_JOURNAL=/tmp/t3-beam-journal.csv /tmp/beam </dev/null >/tmp/beam.out 2>&1 &'
guest_run 'waitfor /dev/beam 10'
guest_root '/tmp/beam-t3 reader'
guest_run '/tmp/beam-t3 2>&1'
if [[ ${2:-} == --with-s0 ]]; then
    guest_put "$scratch"/build/qnx/{gate-core,tracker-in} tests/target/s0_skeleton.sh /tmp
    guest_run 'chmod 755 /tmp/gate-core /tmp/tracker-in'
    guest_run 'sh /tmp/s0_skeleton.sh --inside'
fi
