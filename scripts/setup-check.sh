#!/usr/bin/env bash
set -uo pipefail
cd "$(dirname "$0")/.." || exit 1

quick=false
if [[ ${1:-} == --quick ]]; then
    quick=true
    shift
fi
if (( $# > 2 )) || { $quick && (( $# )); }; then
    printf 'Usage: bash scripts/setup-check.sh [fixed export] [full export]\n'
    printf '       bash scripts/setup-check.sh --quick\n'
    exit 2
fi

missing=0
check() {
    local label=$1 fix=$2
    shift 2
    if "$@" >/dev/null 2>&1; then
        printf 'PASS %s\n' "$label"
    else
        printf 'MISSING %s. %s\n' "$label" "$fix"
        missing=$((missing + 1))
    fi
}

sdp_ready() {
    [[ -d ${QNX_HOST:-} && -d ${QNX_TARGET:-} ]]
}

qcc_ready() {
    local probe
    probe=$(mktemp -d) || return 1
    (
        trap 'rm -f -- "$probe/check.c" "$probe/check"; rmdir -- "$probe"' EXIT
        printf 'int main(void) { return 0; }\n' > "$probe/check.c" &&
            qcc -Vgcc_ntox86_64 "$probe/check.c" -o "$probe/check"
    )
}

file_ready() {
    [[ -f $1 && -r $1 && -s $1 ]]
}

kvm_ready() {
    "${QEMU:-qemu-system-x86_64}" -accel help | grep -qx kvm &&
        python3 -c 'import fcntl; fd = open("/dev/kvm", "r+b"); assert fcntl.ioctl(fd, 0xAE00) == 12'
}

raw_disk_ready() {
    file_ready "$1" && LC_ALL=C qemu-img info "$1" | grep -x 'file format: raw'
}

space_ready() {
    local path=$1
    while [[ ! -e $path ]]; do
        path=$(dirname -- "$path")
    done
    df -Pk -- "$path" | awk -v minimum="$2" 'NR == 2 && $4 >= minimum * 1024 { ok=1 } END { exit !ok }'
}

export_ready() {
    python3 - "$1" "$2" <<'PY'
import csv
import sys
from pathlib import Path

def has_trace(path):
    if not path.is_file():
        return False
    with path.open("rb") as trace:
        return bool(trace.read(1))

folder = Path(sys.argv[1])
table = sys.argv[2]
with (folder / table).open() as source:
    rows = list(csv.DictReader(source, delimiter="\t"))
if not rows:
    raise SystemExit(1)
if table == "split.tsv":
    raise SystemExit(not all(row["patient"] and row["set"] for row in rows))
if table == "signals.tsv":
    rows = [row for row in rows if row["set"] in {"train", "test"}]
raise SystemExit(not rows or not all(has_trace(folder / row["path"]) for row in rows))
PY
}

chromium_ready() {
    "$1" - <<'PY'
from playwright.sync_api import sync_playwright

with sync_playwright() as playwright:
    browser = playwright.chromium.launch()
    browser.close()
PY
}

image=${QVM_IMG:-$HOME/qsti/qemu/output}
check 'QNX SDP environment' 'Run source ~/qnx800/qnxsdp-env.sh.' sdp_ready
check 'qcc x86_64 compiler' 'Source the SDP and install its x86_64 toolchain.' qcc_ready
check 'mkqnximage' 'Source the SDP and install its quick start image package.' command -v mkqnximage
for tool in mkifs mkqnx6fsimg diskimage; do
    check "$tool" 'Source the SDP and install its image tools.' command -v "$tool"
done
check 'make' 'Install make.' command -v make
check 'gcc' 'Install gcc.' command -v gcc
check 'Guest runner' 'Restore tools/qvm or correct QVM_BIN.' file_ready "${QVM_BIN:-tools/qvm}"
check 'qemu-img' 'Install qemu-utils.' command -v qemu-img
check 'QEMU for x86_64' 'Install qemu-system-x86 or correct QEMU.' command -v "${QEMU:-qemu-system-x86_64}"
check 'sshpass' 'Install sshpass.' command -v sshpass
check 'ssh' 'Install openssh-client.' command -v ssh
check 'ssh-keygen' 'Install openssh-client.' command -v ssh-keygen
check 'scp' 'Install openssh-client.' command -v scp
check 'ss' 'Install iproute2.' command -v ss
check 'flock' 'Install util-linux.' command -v flock
check 'python3' 'Install python3.' command -v python3
check 'Python sqlite3' 'Install Ubuntu python3 with SQLite support.' python3 -c 'import sqlite3'
check 'KVM' 'Enable hardware virtualization and give your Linux user access to /dev/kvm.' kvm_ready
check "Image folder $image" 'Follow Get the quick start image in BUILD.md.' test -d "$image"
check 'Image ifs.bin' 'Build the image again in a new folder as shown in BUILD.md.' file_ready "$image/ifs.bin"
check 'Raw image disk-qemu' 'Build the image again in a new folder as shown in BUILD.md.' raw_disk_ready "$image/disk-qemu"
check 'Free disk for the image (1 GiB)' 'Free space on the QVM_IMG filesystem.' space_ready "$image" 1024
check 'Free disk for builds (1 GiB)' 'Free space in the project filesystem.' space_ready "$PWD" 1024
check 'Free disk for temporary files (1 GiB)' 'Free space in the temporary filesystem.' space_ready "${TMPDIR:-/tmp}" 1024
check 'Free disk for guest state (1 GiB)' 'Free space on the QVM_STATE filesystem.' space_ready "${QVM_STATE:-$HOME/qvm}" 1024

if ! $quick; then
    fixed=${1:-build/respdb-gate}
    full=${2:-build/respdb-all}
    gate_python=${BG_GATE_PYTHON:-${BG_PY_ENV:-$HOME/.cache/breath-gate-py}/bin/python}
    browser_python=${BG_T8_PYTHON:-$gate_python}
    check 'Git' 'Install git.' command -v git
    check 'curl' 'Install curl.' command -v curl
    check 'Python venv and pip installer' 'Install python3-venv.' python3 -m ensurepip --version
    check 'Gate Python (NumPy and pandas)' 'Run bash scripts/py-env.sh or correct BG_GATE_PYTHON.' \
        "$gate_python" -c 'import numpy, pandas'
    check 'Console browser (Playwright and Chromium)' 'Run bash scripts/py-env.sh and install browser libraries as shown in BUILD.md.' \
        chromium_ready "$browser_python"
    check 'Fixed export (gate.tsv and traces)' 'Follow Fetch the breathing data in BUILD.md.' export_ready "$fixed" gate.tsv
    check 'Full export (signals.tsv and traces)' 'Follow Fetch the breathing data in BUILD.md.' export_ready "$full" signals.tsv
    check 'Full export (split.tsv)' 'Follow Fetch the breathing data in BUILD.md.' export_ready "$full" split.tsv
    check 'Free disk for gate report (1 GiB)' 'Free space on the BG_GATE_OUTPUT filesystem.' space_ready "${BG_GATE_OUTPUT:-build/gate}" 1024
    check 'Free disk for the gate Python environment (1 GiB)' 'Free space on the BG_PY_ENV filesystem.' \
        space_ready "${BG_PY_ENV:-$HOME/.cache/breath-gate-py}" 1024
fi

if (( missing )); then
    printf '%d checks missing.\n' "$missing"
    exit 1
fi
printf 'All setup checks passed.\n'
