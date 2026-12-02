#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/../.."
mkdir -p build/host
scratch=$(mktemp -d build/host/tracker.XXXXXX)
trap 'rm -f -- "$scratch/test-trace"; rmdir -- "$scratch"' EXIT
status=0
gcc -std=gnu11 -O2 -Wall -Wextra -Werror -Iinclude \
    src/tracker/test_trace.c src/tracker/trace.c -o "$scratch/test-trace" -lm &&
    "$scratch/test-trace" || status=1
PYTHONDONTWRITEBYTECODE=1 "${PYTHON:-python3}" tools/test_respdb.py "$@" || status=1
exit "$status"
