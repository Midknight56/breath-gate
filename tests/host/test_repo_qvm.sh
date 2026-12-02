#!/usr/bin/env bash
# A fresh clone must need nothing outside the repo: every test reaches qvm through tools/qvm.
set -euo pipefail
cd "$(dirname "$0")/../.."
fail() { echo "FAIL: $*"; exit 1; }

[[ -f tools/qvm ]] || fail "tools/qvm is missing"
[[ -f scripts/lib/qvm.sh ]] || fail "scripts/lib/qvm.sh is missing"

# With no qvm on PATH, the helper still finds the repo copy.
out=$(env -i HOME="$HOME" PATH=/usr/bin:/bin bash -c '
    source scripts/lib/guest.sh
    command -v qvm >/dev/null || exit 3
    echo "$QVM_BIN"')
[[ $out == "$PWD/tools/qvm" ]] || fail "guest helper uses '$out', not the repo copy"

# No script names the machine wide copy or skips the helper.
hits=$(grep -rln --include=*.sh -e '/usr/local/bin/q''vm' -e 'command q''vm' scripts tests src probes 2>/dev/null || true)
[[ -z $hits ]] || fail "scripts bypass tools/qvm: $hits"
echo "PASS: tests use the repo's own tools/qvm"
