#!/usr/bin/env bash
# Make (once) the Python environment the gate needs, OUTSIDE the repo, and print its python path.
# Pinned: numpy and pandas for the predictor (src/predictor/README.md), playwright for the console test (T8).
set -euo pipefail
env_dir=${BG_PY_ENV:-$HOME/.cache/breath-gate-py}
stamp="$env_dir/.ready-numpy1.26.4-pandas2.2.3-playwright1.65.3"
if [[ ! -f $stamp ]]; then
    python3 -m venv "$env_dir" >&2
    "$env_dir/bin/pip" install -q --disable-pip-version-check numpy==1.26.4 pandas==2.2.3 playwright==1.65.3 >&2
    "$env_dir/bin/python" -m playwright install chromium >&2
    touch "$stamp"
fi
echo "$env_dir/bin/python"
