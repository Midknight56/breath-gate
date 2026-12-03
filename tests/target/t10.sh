#!/usr/bin/env bash
set -eo pipefail
cd "$(dirname "$0")/../.."
dataset=${1:?Give the full RespDB export folder}
name=${2:-breath-gate-g4-$$}
source_root=${BG_T10_SOURCE_ROOT:-$PWD}
git_command=${BG_T10_GIT:-git}
source scripts/lib/qvm.sh
source "$HOME/qnx800/qnxsdp-env.sh" >/dev/null
set -u

gate_files=(src/gate/core/gate_core.c src/gate/core/gate_core.h src/gate/qnx/gate_main.c)
source_git() { (cd "$source_root" && "$git_command" "$@"); }
start=${BG_T10_START_COMMIT:-$(source_git rev-parse HEAD)}
echo "T10: Start commit $start"
python=${BG_T10_PYTHON:-$(bash scripts/py-env.sh)}
export OPENBLAS_NUM_THREADS=1
mkdir -p build
work=$(mktemp -d build/t10.XXXXXX)
echo "T10: Local run files: $work"
make -s build/qnx/beam build/qnx/gate-core build/qnx/breath-predictor build/qnx/tracker-in
qcc -Vgcc_ntox86_64 -std=gnu11 -O2 -Wall -Wextra -Werror -Iinclude \
    tests/target/t10_state.c -o "$work/t10-state"
"$python" -B src/predictor/train.py --linear "$dataset" "$work/linear.model"
"$python" -B tests/target/t10.py prepare "$dataset" "$work"
sed '1s/BG_PREDICTOR_0.2/BG_PREDICTOR_0.3/' "$work/linear.model" >"$work/invalid.model"
printf 'T10: Model header: '
head -n 1 "$work/linear.model"

owned=0
stop_guest() {
    qvm down "$name" || return 1
    local list
    list=$(qvm list) || return 1
    awk -v name="$name" '$1 == name && $2 == "active" {active=1} END {exit active}' <<<"$list" || return 1
    owned=0
    echo "T10: Guest $name stopped."
}
cleanup() {
    local status=$?
    trap - EXIT
    if ((owned)); then
        if ((status)); then
            QVM_TIMEOUT=10 qvm ssh "$name" 'cat /tmp/t10-*.log' 2>/dev/null || true
        fi
        stop_guest || status=1
    fi
    exit "$status"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

# Check the shared pool before each attempt. Keep the cap in the runner too,
# so another test taking the final slot between list and up cannot overfill it.
if (( ${QVM_MAX:-12} > 12 )); then QVM_MAX=12; fi
export QVM_MAX=${QVM_MAX:-12}
deadline=$((SECONDS + 3600))
while :; do
    list=$(qvm list)
    if awk -v name="$name" '$1 == name && $2 == "active" {active=1} END {exit !active}' <<<"$list"; then
        echo "T10: Guest name already active: $name" >&2
        exit 1
    fi
    active=$(awk '$2 == "active" {count++} END {print count+0}' <<<"$list")
    if ((active < QVM_MAX)); then
        owned=1
        if boot=$(qvm up "$name" 2>&1); then
            printf 'T10: Pool had %d active guests before boot. %s\n' "$active" "$boot"
            break
        fi
        if [[ $boot == *"limit reached"* || $boot == *"already up"* ]]; then
            owned=0
        fi
        if [[ $boot != *"limit reached"* ]]; then
            printf '%s\n' "$boot" >&2
            exit 1
        fi
    fi
    if ((SECONDS >= deadline)); then
        echo "T10: Guest pool stayed full for one hour." >&2
        exit 1
    fi
    printf 'T10: Waiting for a guest slot (%s active).\n' "$active" >&2
    sleep 15
done

qvm put "$name" build/qnx/{beam,gate-core,breath-predictor,tracker-in} \
    "$work"/{t10-state,linear.model,invalid.model,trace.txt} /tmp
qvm ssh "$name" 'chmod 755 /tmp/beam /tmp/gate-core /tmp/breath-predictor /tmp/tracker-in /tmp/t10-state'
status=0
invalid=$(QVM_TIMEOUT=10 qvm ssh "$name" '/tmp/breath-predictor /tmp/invalid.model' 2>&1) || status=$?
if [[ $status != 2 || $invalid != Usage:* ]]; then
    printf 'T10: Invalid guest model check failed (exit %s): %s\n' "$status" "$invalid" >&2
    exit 1
fi
echo "T10: Invalid guest model refused with usage (exit $status)."
qvm sudo "$name" '/tmp/beam </dev/null >/tmp/t10-beam.log 2>&1 &'
qvm ssh "$name" 'set -e
    waitfor /dev/beam 10
    BG_JOURNAL=/tmp/t10-journal.csv /tmp/gate-core --require-prediction </dev/null >/tmp/t10-gate.log 2>&1 &
    waitfor /tmp/t10-journal.csv 10
    /tmp/breath-predictor /tmp/linear.model </dev/null >/tmp/t10-predictor.log 2>&1 &
    waitfor /dev/name/local/breath-predictor 10'
QVM_TIMEOUT=45 qvm ssh "$name" '/tmp/tracker-in --trace /tmp/trace.txt --predictor'
qvm ssh "$name" 'sleep 1; /tmp/t10-state' > "$work/state.txt"
qvm get "$name" /tmp/t10-journal.csv "$work"
"$python" -B tests/target/t10.py check "$work"

actual=$(source_git hash-object "${gate_files[@]}")
expected=$(source_git rev-parse "${gate_files[@]/#/$start:}")
mapfile -t hashes <<< "$actual"
echo 'T10: git hash-object src/gate/core/gate_core.c src/gate/core/gate_core.h src/gate/qnx/gate_main.c'
for i in "${!gate_files[@]}"; do
    printf '%s  %s\n' "${hashes[i]}" "${gate_files[i]}"
done
if [[ $actual != "$expected" ]]; then
    printf 'T10: Gate source differs from %s. Expected:\n%s\n' "$start" "$expected" >&2
    exit 1
fi
stop_guest
printf 'T10 PASS: trained model ran on the guest, 0 open steps outside the window, gate code unchanged (hash %s)\n' "${hashes[0]:0:12}"
