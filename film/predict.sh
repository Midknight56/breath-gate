#!/usr/bin/env bash
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
# Capture clip 04 live on two fresh guests (prediction off and on) and replace it in evidence/film.
set -eo pipefail
python3 -c 'import PIL' || { echo 'Install python3-pil in Ubuntu.' >&2; exit 1; }
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
root=$PWD
# The live "on" side runs the trained 32 reading model; both sides get the 25 readings per second it was trained on.
export BG_LIVE_MODEL=${BG_LIVE_MODEL:-trained}
off_name=${BG_FILM_MACHINE_OFF:-breath-gate-g1-film-3}
on_name=${BG_FILM_MACHINE_ON:-breath-gate-g1-film-4}
work=$(mktemp -d -t breath-predict.XXXXXX)
cleanup() {
    local status=$?
    trap - EXIT
    ((status == 0)) || echo "FAIL film/predict.sh: exit $status" >&2
    if declare -F qvm >/dev/null; then
        qvm down "$off_name" >/dev/null 2>&1 || true
        qvm down "$on_name" >/dev/null 2>&1 || true
    fi
    rm -rf -- "$work"
    exit "$status"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
export PYTHONDONTWRITEBYTECODE=1
source scripts/lib/live.sh

live_prepare
off_url=$(live_start "$off_name" off)
on_url=$(live_start "$on_name" on)
browser=()
if [[ -n ${BG_FILM_BROWSER:-} ]]; then browser=(--browser "$BG_FILM_BROWSER"); fi
mkdir "$work/film"
"$python" -u film/predict.py "$off_url" "$on_url" "$off_name" "$on_name" "$work/console-trace.txt" \
    "$work" "$work/film/04-predict.mp4" "${browser[@]}"
python3 film/predict.py --compose "$work" "$work/film/04-predict.mp4"
cp -- "$work/film/04-predict.mp4" "$work/film/predict-live.json" evidence/film/
