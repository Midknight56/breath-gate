#!/usr/bin/env bash
set -eo pipefail
cd "$(dirname "$0")/../../.."
source "$HOME/qnx800/qnxsdp-env.sh"

export BG_GUEST_NAME=${BG_GUEST_NAME:-l6-sol-b-1}
source scripts/lib/guest.sh
trap guest_down EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

make build/qnx/beam build/qnx/gate-core build/qnx/tracker-in
qcc -Vgcc_ntox86_64 -std=gnu11 -O2 -Wall -Wextra -Werror -Iinclude -Isrc/tracker -Isrc/beam \
    src/gate/qnx/t4.c src/tracker/trace.c -o build/qnx/gate-t4 -lm

if [[ ${1:-} != --smoke ]]; then
    data=${1:?Pass the directory with gate.tsv and traces, or --smoke}
    tar -C "$data" -czf build/qnx/gate-t4-data.tgz gate.tsv traces
fi

deadline=$((SECONDS + 3600))
until guest_up >build/qnx/gate-t4-guest.log 2>&1; do
    cat build/qnx/gate-t4-guest.log >&2
    grep -Fq "limit reached: 10 machines are up" build/qnx/gate-t4-guest.log || exit 1
    ((SECONDS < deadline)) || exit 1
    sleep 30
done
guest_put build/qnx/{beam,gate-core,gate-t4,tracker-in} tests/target/s0_skeleton.sh /tmp
guest_run 'chmod 755 /tmp/beam /tmp/gate-core /tmp/gate-t4 /tmp/tracker-in'
guest_root '/tmp/beam </dev/null >/tmp/beam.out 2>&1 &'
guest_run 'waitfor /dev/beam 10'
if [[ ${1:-} != --smoke ]]; then
    guest_put build/qnx/gate-t4-data.tgz /tmp
    guest_run 'mkdir /tmp/gate-t4-work && cd /tmp/gate-t4-work && tar -xzf /tmp/gate-t4-data.tgz'
else
    guest_run 'mkdir /tmp/gate-t4-work'
fi
guest_run '(cd /tmp/gate-t4-work && exec /tmp/gate-core) </dev/null >/tmp/gate-t4.out 2>&1 &
    waitfor /dev/name/local/breath-gate 10'
guest_root '/tmp/gate-t4 reader'
if [[ ${1:-} == --smoke ]]; then
    guest_run 'cd /tmp/gate-t4-work && /tmp/gate-t4 gate-journal.csv'
else
    guest_run 'cd /tmp/gate-t4-work && /tmp/gate-t4 gate-journal.csv --traces'
fi
guest_run 'slay -s TERM gate-core; exit 0'
guest_run 'sh /tmp/s0_skeleton.sh --inside'
if [[ ${1:-} != --smoke ]]; then
    QVM_TIMEOUT=${QVM_TIMEOUT:-1800} guest_run 'cd /tmp/gate-t4-work && /tmp/gate-t4 --sweep'
fi
