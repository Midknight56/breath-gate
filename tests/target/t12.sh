#!/usr/bin/env bash
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
set -euo pipefail
cd "$(dirname "$0")/../.."
source "$HOME/qnx800/qnxsdp-env.sh" >/dev/null
source scripts/lib/qvm.sh

scratch=$(mktemp -d /tmp/exhale-boot.XXXXXX)
name=${1:-breath-gate-g13-$$}
pid=
cleanup() {
    local status=$?
    if [[ -n $pid ]]; then
        kill "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
    fi
    if (( status != 0 )) && [[ -f $scratch/console.log ]]; then
        tail -n 20 "$scratch/console.log" >&2
    fi
    rm -rf -- "$scratch"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

fail() { printf 'T12 FAIL: %s\n' "$*" >&2; exit 1; }

if ! bash scripts/build-image.sh "$scratch/image" >"$scratch/build.log" 2>&1; then
    cat "$scratch/build.log" >&2
    fail 'image build failed'
fi

while true; do
    machines=$(qvm list)
    active=$(awk '$2 == "active" { n++ } END { print n+0 }' <<< "$machines")
    (( active <= 10 )) && break
    printf 'Waiting for a guest slot (%s active)\n' "$active" >&2
    sleep 10
done

port=
for ((attempt=0; attempt<20; ++attempt)); do
    candidate=$((40000 + RANDOM % 10000))
    listeners=$(ss -H -ltn "sport = :$candidate")
    if [[ -z $listeners ]]; then
        port=$candidate
        break
    fi
done
[[ -n $port ]] || fail 'no free guest port'
BG_SSH_PORT=$port bash scripts/run-qemu.sh "$scratch/image/output" -name "$name" \
    </dev/null >"$scratch/console.log" 2>&1 &
pid=$!

guest_read() {
    timeout "${read_timeout:-90}" ssh -n -F /dev/null -o BatchMode=yes -o IdentitiesOnly=yes \
        -o StrictHostKeyChecking=accept-new -o "UserKnownHostsFile=$scratch/known_hosts" \
        -o ConnectTimeout=3 -o LogLevel=ERROR -i "$scratch/image/guest-key" \
        -p "$port" root@127.0.0.1 "$@"
}

ready=false
for ((attempt=0; attempt<180; ++attempt)); do
    kill -0 "$pid" 2>/dev/null || fail 'machine stopped during boot'
    if [[ $(ss -H -ltnp "sport = :$port") == *"pid=$pid,"* ]] &&
        read_timeout=5 guest_read true 2>/dev/null; then
        ready=true
        break
    fi
    sleep 1
done
$ready || fail 'machine did not accept its image key'

# The image performs both permission checks. This connection only inspects boot state.
boot=$(guest_read '
    cd /data/exhale || exit 1
    attempt=0
    until grep -qx "Exhale Gate started by the image at boot" boot.log 2>/dev/null; do
        attempt=$((attempt + 1))
        if [ "$attempt" -ge 30 ]; then
            cat boot.log >&2
            exit 1
        fi
        sleep 1
    done
    cat boot.log
') || fail 'missing startup record'
processes=$(guest_read 'pidin -F "%a %n"')
count=0
for process in beam gate-core breath-predictor bg-console; do
    boot_pid=$(awk -v name="$process" '$1 == "rc:" && $2 == name && $3 == "pid" { print $4 }' <<< "$boot")
    [[ $boot_pid =~ ^[1-9][0-9]*$ ]] || fail "missing or duplicate boot process $process"
    awk -v pid="$boot_pid" -v path="data/exhale/$process" '
        { sub(/^\//, "", $2) }
        $1 == pid && $2 == path { found=1 }
        END { exit !found }' <<< "$processes" || fail "boot process $process is gone"
    count=$((count + 1))
done
grep -qx 'rc: beam before controller: OFF' <<< "$boot" || fail 'no OFF record before controller startup'
[[ $(guest_read 'cat /dev/beam') == OFF ]] || fail 'beam is no longer OFF'
# The controller records transitions. Its initial OFF state leaves an empty journal.
guest_read 'test -f /data/exhale/run/gate-journal.csv && test ! -s /data/exhale/run/gate-journal.csv' ||
    fail 'journal is missing or records a beam transition'

console_log=$(guest_read 'cat /data/exhale/run/console.out')
denial=$(sed -nE 's/^console: beam write open refused with (EACCES|EPERM)$/\1/p' <<< "$console_log")
[[ $denial == EACCES || $denial == EPERM ]] || fail 'missing console write denial'
beam_log=$(guest_read 'cat /data/exhale/run/beam.out')
fork_denial=$(sed -nE 's/^beam: fork refused with (EPERM)$/\1/p' <<< "$beam_log")
[[ $fork_denial == EPERM ]] || fail 'missing beam fork denial'

printf 'T12: 1 stack started by the image at boot (%s of 4 processes running)\n' "$count"
printf 'T12: beam OFF before controller start and after boot (0 openings)\n'
printf 'T12: console write open refused with %s\n' "$denial"
printf 'T12: beam fork refused with %s\n' "$fork_denial"
