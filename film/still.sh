#!/usr/bin/env bash
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
# One real picture of the live therapist page (1920 by 1080) from a fresh guest. Usage: bash film/still.sh <output.png>
set -eo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
root=$PWD
output=$(realpath -m -- "${1:?Usage: bash film/still.sh <output.png>}")
name=${BG_FILM_MACHINE:-breath-gate-g1-still-1}
work=$(mktemp -d -t breath-still.XXXXXX)
cleanup() {
    local status=$?
    trap - EXIT
    qvm down "$name" >/dev/null 2>&1 || true
    rm -rf -- "$work"
    exit "$status"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
export PYTHONDONTWRITEBYTECODE=1
source scripts/lib/live.sh
live_prepare
url=$(live_start "$name" off)
browser=()
if [[ -n ${BG_FILM_BROWSER:-} ]]; then browser=(--browser "$BG_FILM_BROWSER"); fi
"$python" -u film/still.py "$url" "$name" "$output" "${browser[@]}"
