#!/usr/bin/env bash
# Source from a test running in the project root. Each test owns its guest.
source "$(dirname "${BASH_SOURCE[0]}")/qvm.sh"
guest_name=${BG_GUEST_NAME:-breath-gate-$$}
guest_transport=
guest_pid=
guest_keys=
guest_owned=0

guest_ssh() {
    SSHPASS=${BG_GUEST_PASSWORD:-qnxuser} timeout "${BG_SSH_TIMEOUT:-90}" sshpass -e ssh \
        -o StrictHostKeyChecking=accept-new -o "UserKnownHostsFile=$guest_keys" \
        -o ConnectTimeout=3 -o LogLevel=ERROR -p 2222 qnxuser@127.0.0.1 "$@"
}

guest_up() {
    if command -v qvm >/dev/null && [ "${BG_GUEST_BACKEND:-auto}" != qemu ]; then
        guest_transport=qvm
        local result
        if result=$(qvm up "$guest_name" 2>&1); then
            guest_owned=1
            return 0
        fi
        # A readiness timeout occurs after the runner created this machine.
        case "$result" in *"did not answer ssh"*|*"stopped while booting"*) guest_owned=1;; esac
        printf '%s\n' "$result" >&2
        return 1
    fi

    guest_transport=qemu
    : "${QNX_IMAGE_DIR:?Set QNX_IMAGE_DIR to the stock image output folder}"
    for program in ssh sshpass scp ss; do command -v "$program" >/dev/null || return 1; done
    if [ -n "$(ss -H -ltn 'sport = :2222')" ]; then
        echo "Local port 2222 is in use" >&2
        return 1
    fi
    mkdir -p build/guest
    guest_keys=$(mktemp build/guest/known_hosts.XXXXXX)
    bash scripts/run-qemu.sh "$QNX_IMAGE_DIR" </dev/null >"$guest_keys.console" 2>&1 &
    guest_pid=$!
    guest_owned=1
    local attempt
    for ((attempt=0; attempt<90; attempt++)); do
        if ! kill -0 "$guest_pid" 2>/dev/null; then
            tail -n 5 "$guest_keys.console" >&2
            return 1
        fi
        if BG_SSH_TIMEOUT=5 guest_ssh true </dev/null 2>/dev/null; then
            kill -0 "$guest_pid" 2>/dev/null && return 0
        fi
        sleep 1
    done
    echo "Guest did not accept the test connection" >&2
    return 1
}

guest_put() {
    if [ "$guest_transport" = qvm ]; then
        qvm put "$guest_name" "$@"
    else
        local files=("$@") destination=${!#}
        unset 'files[-1]'
        SSHPASS=${BG_GUEST_PASSWORD:-qnxuser} sshpass -e scp -q \
            -o StrictHostKeyChecking=yes -o "UserKnownHostsFile=$guest_keys" \
            -P 2222 "${files[@]}" "qnxuser@127.0.0.1:$destination"
    fi
}

guest_run() {
    if [ "$guest_transport" = qvm ]; then
        qvm ssh "$guest_name" "$@"
    else
        guest_ssh "$@"
    fi
}

guest_root() {
    if [ "$guest_transport" = qvm ]; then
        qvm sudo "$guest_name" "$@"
    else
        printf '%s\n' "${BG_GUEST_PASSWORD:-qnxuser}" | guest_ssh "sudo -S -p '' sh -c $(printf '%q' "$1")"
    fi
}

guest_down() {
    [ "$guest_owned" = 1 ] || return 0
    if [ "$guest_transport" = qvm ]; then
        qvm down "$guest_name"
    else
        kill "$guest_pid" 2>/dev/null || true
        wait "$guest_pid" 2>/dev/null || true
        rm -f -- "$guest_keys"
    fi
    guest_owned=0
}
