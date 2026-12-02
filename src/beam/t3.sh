#!/usr/bin/env bash
set -eo pipefail
cd "$(dirname "$0")/../.."
source "$HOME/qnx800/qnxsdp-env.sh"

export BG_GUEST_NAME=${1:-l6-sol-b-1}
source scripts/lib/guest.sh
trap guest_down EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

make build/qnx/beam
qcc -Vgcc_ntox86_64 -std=gnu11 -O2 -Wall -Wextra -Werror \
    -Iinclude src/beam/t3.c -o build/qnx/beam-t3
if [[ ${2:-} == --with-s0 ]]; then
    make build/qnx/gate-core build/qnx/tracker-in
fi

deadline=$((SECONDS + 3600))
until guest_up >build/qnx/beam-t3-guest.log 2>&1; do
    cat build/qnx/beam-t3-guest.log >&2
    grep -Fq "limit reached: 10 machines are up" build/qnx/beam-t3-guest.log || exit 1
    ((SECONDS < deadline)) || exit 1
    sleep 30
done
guest_put build/qnx/{beam,beam-t3} /tmp
guest_run 'chmod 755 /tmp/beam /tmp/beam-t3'
guest_root '/tmp/beam </dev/null >/tmp/beam.out 2>&1 &'
guest_run 'waitfor /dev/beam 10'
guest_root '/tmp/beam-t3 reader'
guest_run '/tmp/beam-t3 2>&1'
if [[ ${2:-} == --with-s0 ]]; then
    guest_put build/qnx/{gate-core,tracker-in} tests/target/s0_skeleton.sh /tmp
    guest_run 'chmod 755 /tmp/gate-core /tmp/tracker-in'
    guest_run 'sh /tmp/s0_skeleton.sh --inside'
fi
