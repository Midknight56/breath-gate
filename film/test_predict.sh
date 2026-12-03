#!/usr/bin/env bash
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
root=$PWD
database=${1:?Give the path to the verified recording database}
python=${PYTHON:-python3}
mkdir -p build/host
work=$(mktemp -d "$root/build/host/predict.XXXXXX")
mkdir "$work/baseline" "$work/trained"
source scripts/lib/live.sh

# Use the same preparation as the live film, without guest setup.
export PYTHONDONTWRITEBYTECODE=1
BG_LIVE_MODEL= work="$work/baseline" live_prepare_trace "$database"
BG_LIVE_MODEL=trained work="$work/trained" live_prepare_trace "$database"
gcc -std=gnu11 -O2 -Wall -Wextra -Werror -Iinclude -Isrc/gate/core -Isrc/predictor -Isrc/tracker \
    film/predict_replay.c src/gate/core/gate_core.c src/predictor/predictor.c src/tracker/trace.c \
    -lm -o "$work/replay"
"$python" film/test_predict.py "$work"
