#!/usr/bin/env bash

source "$(dirname "${BASH_SOURCE[0]}")/../../scripts/lib/qvm.sh"
[[ -f $QVM_BIN ]] || return 0

# Retry a full pool (the runner can change its machine limit) and a machine that never answered ssh.
qvm() {
    if [[ ${1:-} != up ]]; then
        bash "$QVM_BIN" "$@"
        return
    fi

    local result status deadline=$((SECONDS + 3600)) boots=0
    until result=$(bash "$QVM_BIN" "$@" 2>&1); do
        status=$?
        # A slow start on a busy PC: the machine booted but never answered ssh. Stop it and
        # start it again, at most 3 starts in all.
        if [[ $result == *"did not answer ssh"* ]]; then
            bash "$QVM_BIN" down "$2" >/dev/null 2>&1 || true
            boots=$((boots + 1))
            if ((boots < 3)); then continue; fi
            printf '%s\n' "$result" >&2
            return "$status"
        fi
        if [[ $result != *"limit reached:"*"machines are up"* ]] || ((SECONDS >= deadline)); then
            printf '%s\n' "$result" >&2
            return "$status"
        fi
        sleep 30
    done
    printf '%s\n' "$result"
}
export -f qvm
