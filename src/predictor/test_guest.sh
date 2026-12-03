#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
source scripts/lib/qvm.sh
model=${1:?Give the trained model path}
read -r version delay history <"$model"
[[ "$version" == BG_PREDICTOR_0.1 && "$delay" == 480 && "$history" =~ ^[0-9]+$ ]]

: "${QNX_HOST:?Source the QNX kit environment first}"
make build/qnx/breath-predictor build/qnx/predictor-check
name=${BG_GUEST_NAME:-breath-gate-g3-3}
log=$(mktemp build/predictor-boot.XXXXXX)
booted=0
trap 'rm -f -- "$log"; if (( booted )); then qvm down "$name"; fi' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
deadline=$((SECONDS + 3600))
while ! qvm up "$name" >"$log" 2>&1; do
    if ! grep -q 'limit reached: 10 machines are up' "$log" ||
       (( SECONDS >= deadline )); then
        cat "$log"
        exit 1
    fi
    echo "Guest pool full. Waiting 30 seconds."
    sleep 30
done
booted=1

qvm put "$name" build/qnx/breath-predictor build/qnx/predictor-check "$model" /tmp
model_name=${model##*/}
[[ "$model_name" =~ ^[a-zA-Z0-9_.-]+$ ]]
timeout 35s qvm ssh "$name" "
set -eu
cd /tmp
chmod 755 ./breath-predictor ./predictor-check
./breath-predictor './$model_name' </dev/null >predictor.out 2>&1 &
runner=\$!
trap 'kill \"\$runner\" 2>/dev/null || true; cat predictor.out' EXIT
waitfor /dev/name/local/breath-predictor 10
./predictor-check '$history'
"
qvm down "$name"
booted=0
echo "PASS: test guest stopped"
