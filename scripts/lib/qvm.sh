#!/usr/bin/env bash
# Use the repo's own copy of qvm (tools/qvm), so a fresh clone needs nothing outside the repo.
# Set QVM_BIN to use another copy.
QVM_BIN=${QVM_BIN:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)/tools/qvm}
export QVM_BIN
qvm() { bash "$QVM_BIN" "$@"; }
export -f qvm
