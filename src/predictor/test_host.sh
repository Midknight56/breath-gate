#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
make build/host/test_t6
build/host/test_t6

if [ "$#" -gt 0 ]; then
    dataset=$1
    python=${PYTHON:-build/predictor-env/bin/python}
    "$python" -B src/predictor/train.py "$dataset" build/predictor.model
    "$python" -B src/predictor/test_t6.py "$dataset" build/predictor.model build/host/test_t6
fi
