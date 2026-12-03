#!/usr/bin/env bash
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
# One command start: build, boot one fresh QNX guest, start the beam, the controller, the
# predictor and the console, replay one real breathing trace, and print the console address.
# Open the address in a browser. Press Ctrl+C to stop; the guest is stopped and removed.
# Usage: bash scripts/demo.sh [--seconds N]
set -eo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
root=$PWD
seconds=0
if [[ ${1:-} == --seconds && ${2:-} =~ ^[0-9]+$ ]]; then
    seconds=$2
elif [[ $# -ne 0 ]]; then
    echo 'Usage: bash scripts/demo.sh [--seconds N]' >&2
    exit 2
fi
name=${BG_DEMO_MACHINE:-breath-gate-g2}
work=$(mktemp -d -t breath-demo.XXXXXX)
cleanup() {
    local status=$?
    trap - EXIT
    if declare -F qvm >/dev/null; then qvm down "$name" >/dev/null 2>&1 || true; fi
    rm -rf -- "$work"
    exit "$status"
}
trap cleanup EXIT
trap 'exit 0' INT
trap 'exit 143' TERM
export PYTHONDONTWRITEBYTECODE=1
source scripts/lib/live.sh

echo 'Building and booting one QNX guest...'
live_prepare >/dev/null
url=$(live_start "$name" on)
qvm ssh "$name" '/tmp/tracker-in --trace /tmp/console-trace.txt --predictor </dev/null >/tmp/film-tracker.log 2>&1 &'
echo "Exhale Gate is running on QNX. Open the therapist console: $url"
echo 'The guest replays one RespDB breathing trace with the predictor on. Press Ctrl+C to stop.'
started=$SECONDS
while ((seconds == 0 || SECONDS - started < seconds)); do
    state=$(curl -fsS --max-time 2 "$url/state")
    "$python" -c 'import json, sys
s = json.loads(sys.argv[1])["state"] or {}
print("beam", "ON " if s.get("beamOn") else "OFF", " readings", s.get("samples", 0),
      " duty", round(s.get("dutyPpm", 0) / 10000, 1), "%", flush=True)' "$state"
    sleep 2
done
