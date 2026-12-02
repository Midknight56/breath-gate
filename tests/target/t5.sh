#!/usr/bin/env bash
set -eo pipefail
cd "$(dirname "$0")/../.."
source "$HOME/qnx800/qnxsdp-env.sh"

export BG_GUEST_NAME=${BG_GUEST_NAME:-l6-sol-b-2}
source scripts/lib/guest.sh
scratch=$(mktemp -d)
trap 'guest_down; rm -r -- "$scratch"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

for path in Makefile src include sim tests; do ln -s "$PWD/$path" "$scratch/$path"; done
make -s -C "$scratch" build/qnx/{beam,gate-core,gate-core-test}
qcc -Vgcc_ntox86_64 -std=gnu11 -O2 -Wall -Wextra -Werror \
    -Iinclude -Isrc/beam -Isrc/gate/qnx tests/target/t5.c -o "$scratch/gate-t5"

deadline=$((SECONDS + 3600))
until guest_up >"$scratch/guest.log" 2>&1; do
    if ! grep -Fq 'limit reached: 10 machines are up' "$scratch/guest.log" ||
       ((SECONDS >= deadline)); then
        cat "$scratch/guest.log" >&2
        exit 1
    fi
    sleep 30
done

guest_put "$scratch"/build/qnx/{beam,gate-core,gate-core-test} "$scratch/gate-t5" /tmp
guest_run 'chmod 755 /tmp/beam /tmp/gate-core /tmp/gate-core-test /tmp/gate-t5'
guest_root 'umask 022; BG_BEAM_JOURNAL=/tmp/t5-beam-journal.csv /tmp/beam </dev/null >/tmp/t5-beam.log 2>&1 &'
export QVM_TIMEOUT=${QVM_TIMEOUT:-300}
guest_run 'waitfor /dev/beam 10 && /tmp/gate-t5'
