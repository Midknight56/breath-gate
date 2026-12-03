#!/usr/bin/env bash
if [ "${1:-}" = --inside ]; then
    set -eu
    cd /tmp
    shift
    for trace do
        ./tracker-check "$trace" </dev/null >tracker-check.out 2>&1 &
        receiver=$!
        trap 'kill "$receiver" 2>/dev/null || true' EXIT
        waitfor /dev/name/local/breath-gate 10 || { cat tracker-check.out; exit 1; }
        ./tracker-in --trace "$trace" || { cat tracker-check.out; exit 1; }
        wait "$receiver" || { cat tracker-check.out; exit 1; }
        trap - EXIT
        cat tracker-check.out
    done
    if ./tracker-in --trace truncated.txt >tracker-invalid.out 2>&1; then
        echo "Tracker accepted a truncated trace"
        exit 1
    fi
    grep -q 'Invalid trace' tracker-invalid.out
    echo "PASS: guest tracker rejected the truncated trace"
    exit 0
fi

set -euo pipefail
cd "$(dirname "$0")/../.."
export BG_GUEST_NAME=${BG_GUEST_NAME:-breath-gate-g3-1}
export BG_GUEST_BACKEND=qvm
dataset=${1:?Give the export directory containing gate.tsv}
source scripts/lib/guest.sh
paths=$(python3 - "$dataset" <<'PY'
import csv
from pathlib import Path
import sys

dataset = Path(sys.argv[1])
with (dataset / "gate.tsv").open() as stream:
    traces = list(csv.DictReader(stream, delimiter="\t"))
for rate in ("25", "66"):
    trace = min((row for row in traces if row["rate_hz"] == rate),
                key=lambda row: int(row["samples"]))
    print(dataset / trace["path"])
PY
)
mapfile -t traces <<< "$paths"
command -v qvm >/dev/null
for file in build/qnx/{tracker-in,tracker-check,beam,gate-core} "${traces[@]}"; do
    [ -r "$file" ] || { echo "Missing test input: $file"; exit 1; }
done
boot_log=$(mktemp build/tracker-boot.XXXXXX)
trap 'rm -f -- "$boot_log"; guest_down' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
deadline=$((SECONDS + 3600))
while ! guest_up >"$boot_log" 2>&1; do
    if ! grep -q 'limit reached: 10 machines are up' "$boot_log" ||
       [ "$SECONDS" -ge "$deadline" ]; then
        cat "$boot_log"
        exit 1
    fi
    echo "Guest pool full. Retrying in 30 seconds."
    sleep 30
done

guest_put build/qnx/{tracker-in,tracker-check,beam,gate-core} \
    src/tracker/test_guest.sh src/tracker/truncated.txt tests/target/s0_skeleton.sh \
    "${traces[@]}" /tmp
guest_run 'chmod 755 /tmp/tracker-in /tmp/tracker-check /tmp/beam /tmp/gate-core'
guest_run "sh /tmp/test_guest.sh --inside ${traces[0]##*/} ${traces[1]##*/}"
guest_root '/tmp/beam </dev/null >/tmp/beam.out 2>&1 &'
guest_run 'sh /tmp/s0_skeleton.sh --inside'
guest_down
echo "PASS: test guest stopped"
