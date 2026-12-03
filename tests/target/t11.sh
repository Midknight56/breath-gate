#!/usr/bin/env bash
set -eo pipefail
cd "$(dirname "$0")/../.."
dataset=${1:?Give the full RespDB export folder}
name=${2:-breath-gate-g9-$$}
[[ $name =~ ^breath-gate-g9-[0-9]{1,16}$ ]] || { echo "Invalid guest name: $name" >&2; exit 2; }

source scripts/lib/qvm.sh
source "$HOME/qnx800/qnxsdp-env.sh" >&2
set -u
python=${BG_T11_PYTHON:-$(bash scripts/py-env.sh)}
mkdir -p build
work=$(mktemp -d build/t11.XXXXXX)
echo "T11 run files: $work" >&2
make -s build/qnx/{beam,gate-core,breath-predictor,tracker-in}
qcc -Vgcc_ntox86_64 -std=gnu11 -O2 -Wall -Wextra -Werror -Iinclude -Isrc/beam -Isrc/tracker \
    tests/target/t11.c src/tracker/trace.c -lm -o "$work/t11"
cp build/qnx/breath-predictor "$work/predictor"
cp build/qnx/tracker-in "$work/tracker"
"$python" -B tests/target/t11.py prepare "$dataset" "$work" >&2

owned=0
cleanup() {
    local status=$?
    if ((owned)); then
        qvm down "$name" >&2 || status=1
        local list
        if ! list=$(qvm list) ||
            awk -v name="$name" '$1 == name && $2 == "active" {found=1} END {exit !found}' <<<"$list"; then
            echo "Could not confirm $name is down" >&2
            status=1
        fi
    fi
    exit "$status"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

export QVM_MAX=${QVM_MAX:-12}
if ((QVM_MAX > 12)); then QVM_MAX=12; fi
while :; do
    list=$(qvm list)
    if awk -v name="$name" '$1 == name && $2 == "active" {found=1} END {exit !found}' <<<"$list"; then
        echo "Guest already active: $name" >&2
        exit 1
    fi
    active=$(awk '$2 == "active" {count++} END {print count+0}' <<<"$list")
    if ((active < QVM_MAX)); then
        owned=1
        if boot=$(qvm up "$name" 2>&1); then break; fi
        case "$boot" in
            *"limit reached"*) owned=0 ;;
            *"already up"*) owned=0; echo "$boot" >&2; exit 1 ;;
            *) echo "$boot" >&2; exit 1 ;;
        esac
    fi
    echo "Waiting for a guest slot ($active active)" >&2
    sleep 15
done

qvm put "$name" build/qnx/{beam,gate-core} "$work"/{t11,tracker,predictor,trace.txt} \
    src/predictor/linear.model /tmp
qvm ssh "$name" 'chmod 755 /tmp/beam /tmp/gate-core /tmp/t11 /tmp/tracker /tmp/predictor'
qvm sudo "$name" '/tmp/beam </dev/null >/tmp/t11-beam.log 2>&1 &'
qvm ssh "$name" 'set -e
    waitfor /dev/beam 10
    BG_JOURNAL=/tmp/t11-journal.csv /tmp/gate-core --require-prediction </dev/null >/tmp/t11-gate.log 2>&1 &'
QVM_TIMEOUT=55 qvm ssh "$name" /tmp/t11 >"$work/phases.csv"
qvm get "$name" /tmp/t11-journal.csv "$work"
"$python" -B tests/target/t11.py check "$work"
