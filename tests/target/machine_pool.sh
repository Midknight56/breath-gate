#!/usr/bin/env bash

type -P qvm >/dev/null || return 0

# Retry only a full pool. The runner can change its machine limit.
qvm() {
    if [[ ${1:-} != up ]]; then
        command qvm "$@"
        return
    fi

    local result status deadline=$((SECONDS + 3600))
    until result=$(command qvm "$@" 2>&1); do
        status=$?
        if [[ $result != *"limit reached:"*"machines are up"* ]] || ((SECONDS >= deadline)); then
            printf '%s\n' "$result" >&2
            return "$status"
        fi
        sleep 30
    done
    printf '%s\n' "$result"
}
export -f qvm
