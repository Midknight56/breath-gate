#!/usr/bin/env bash
set -euo pipefail

machine=${1:?usage: bash probes/C1/test.sh MACHINE or --build-only}
remote=/tmp/breath-c1
here=$(cd "$(dirname "$0")" && pwd)
source "$here/../../scripts/lib/qvm.sh"
build=$(mktemp -d)
trap 'rm -f "$build/c1-play"; rmdir "$build"' EXIT
if ! qcc -Vgcc_ntox86_64 -std=c11 -Wall -Wextra -Werror "$here/play.c" -o "$build/c1-play" -lm; then
    echo "FAIL: could not build the playback probe"
    exit 1
fi
echo "PASS: playback probe built"
if [[ "$machine" == --build-only ]]; then
    exit 0
fi
for file in treatment-66.txt planning-25.txt; do
    if [[ ! -f $here/$file ]]; then
        echo "FAIL: $file is missing. Make it first: python3 probes/C1/respdb.py PUBLISHED_RESPDB_FILE"
        exit 1
    fi
done
qvm ssh "$machine" "mkdir -p $remote"
qvm put "$machine" "$build/c1-play" "$here/treatment-66.txt" "$here/planning-25.txt" "$remote"

for file in treatment-66.txt planning-25.txt; do
    rate=${file%.txt}
    rate=${rate##*-}
    output=$(timeout 90s qvm sudo "$machine" "$remote/c1-play $rate $remote/$file") || {
        echo "FAIL: playback command failed for $rate samples per second"
        exit 1
    }
    printf '%s\n' "$output"
    python3 - "$here/$file" "$rate" "$output" <<'PY'
from pathlib import Path
import math
import sys

path, rate, output = sys.argv[1:]
rate = int(rate)
data = Path(path)
values = [float(line) for line in data.read_text().splitlines()
          if line and not line.startswith("#")]
assert len(values) > 1 and all(map(math.isfinite, values)), "invalid trace"
assert data.stat().st_size < 1_000_000, "trace exceeds 1 MB"
fields = dict(field.split("=") for field in output.split())
assert int(fields["rate"]) == rate, "wrong playback rate"
assert int(fields["sent"]) == int(fields["received"]) == len(values), "sample count mismatch"
assert int(fields["intervals"]) == len(values) - 1, "interval count mismatch"
assert 0 <= int(fields["over_2ms"]) <= len(values) - 1, "invalid jitter count"
target = 1000 / rate
assert abs(float(fields["mean_ms"]) - target) <= target * 0.01, "mean rate more than 1% off"
print(f"PASS: full trace at {rate} samples per second")
PY
done

if output=$(timeout 10s qvm sudo "$machine" "$remote/c1-play 25 /dev/null" 2>&1) ||
   [[ "$output" != *"play trace: Invalid argument"* ]]; then
    printf 'FAIL: empty trace was not rejected as expected\n%s\n' "$output"
    exit 1
fi
echo "PASS: empty trace rejected"
