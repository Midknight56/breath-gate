#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."

guide=codelab/markdown/permit-that-expires/permit-that-expires.md
if [[ ! -f "$guide" ]]; then
    printf 'FAIL: Codelab guide is missing.\n' >&2
    exit 1
fi

QVM_BIN="$PWD/tools/qvm"
source scripts/lib/qvm.sh
export CODELAB_GUEST=breath-gate-g1-lab-1
exec 9>"${TMPDIR:-/tmp}/permit-codelab-$UID.lock"
flock -n 9 || { printf 'FAIL: A codelab check is already running.\n' >&2; exit 1; }

guest_active() {
    qvm list | awk -v name="$CODELAB_GUEST" '$1 == name && $2 == "active" { found=1 } END { exit !found }'
}

if guest_active; then
    printf 'FAIL: The lab guest is already in use.\n' >&2
    exit 1
fi

export CODELAB_TEST_DIR
CODELAB_TEST_DIR=$(mktemp -d)
cleanup() {
    local result=$?
    if [[ -f "$CODELAB_TEST_DIR/guest.log" ]]; then
        qvm down "$CODELAB_GUEST" >/dev/null 2>&1 || result=1
        if guest_active; then
            printf 'FAIL: The lab guest is still running.\n' >&2
            result=1
        else
            printf 'Test guest stopped.\n'
        fi
    fi
    rm -r -- "$CODELAB_TEST_DIR"
    exit "$result"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

start_test_guest() {
    if ! qvm up "$CODELAB_GUEST" >"$CODELAB_TEST_DIR/guest.log" 2>&1; then
        printf 'FAIL: Could not prepare the lab guest.\n' >&2
        sed -n '/^qvm: /p' "$CODELAB_TEST_DIR/guest.log" >&2
        return 1
    fi
    qvm ssh "$CODELAB_GUEST" true
    QSTI_PORT=$(qvm info "$CODELAB_GUEST" | sed -n 's/^ssh_port=\([0-9]*\) .*/\1/p')
    [[ "$QSTI_PORT" =~ ^[0-9]+$ ]]
    SSHPASS=qnxuser
}
export -f start_test_guest

python3 - "$guide" "$CODELAB_TEST_DIR" <<'PY'
from pathlib import Path
import re
import shlex
import subprocess
import sys

guide = Path(sys.argv[1]).read_text(encoding="utf-8")
folder = Path(sys.argv[2])
blocks = re.findall(r"^(?:(<!-- fresh guest -->)\n\n)?```(bash|text)\n(.*?)^```[ \t]*$", guide, re.M | re.S)
kinds = [kind for _, kind, _ in blocks]
if len(blocks) < 10 or kinds != ["bash", "text"] * (len(blocks) // 2):
    sys.exit("FAIL: Each command block needs an output block.")
if sum(bool(marker) for marker, _, _ in blocks) != 1 or any(
    marker and kind != "bash" for marker, kind, _ in blocks
):
    sys.exit("FAIL: Mark the first step that needs the guest.")

runner = folder / "steps.sh"
commands = ["set -eo pipefail", "exec 8>&2"]
for step, ((marker, _, command), (_, _, expected)) in enumerate(zip(blocks[::2], blocks[1::2]), 1):
    lines = expected.splitlines()
    if not lines or not all(lines):
        sys.exit(f"FAIL: Step {step} needs nonempty output lines.")
    output = shlex.quote(str(folder / f"step{step}.log"))
    expectation = folder / f"step{step}.expected"
    expectation.write_text(expected, encoding="utf-8")
    commands.append(f"printf 'Step {step}\\n'")
    if marker:
        commands.append("start_test_guest")
    commands.extend([
        f"step_log={output}",
        f"trap 'cat \"$step_log\" >&8; printf \"FAIL: Step {step} command exited with an error.\\n\" >&8' ERR",
        "{",
        command,
        '} >"$step_log" 2>&1',
        "trap - ERR",
        'cat "$step_log"',
        f'diff -u -- {shlex.quote(str(expectation))} "$step_log"',
    ])

runner.write_text("\n".join(commands) + "\n", encoding="utf-8")
result = subprocess.run(["timeout", "--kill-after=10s", "8m", "bash", str(runner)], stdin=subprocess.DEVNULL)
if result.returncode:
    sys.exit(result.returncode)
print("PASS: All codelab output lines matched.")
PY
