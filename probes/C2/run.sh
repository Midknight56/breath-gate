#!/usr/bin/env bash
set -eo pipefail

if [[ $# != 2 || ( $2 != red && $2 != green ) ]]; then
    echo "Usage: bash probes/C2/run.sh GUEST red|green" >&2
    exit 2
fi

guest=$1
mode=$2
probe=$(cd -- "$(dirname -- "$0")" && pwd)
source "$probe/../../scripts/lib/qvm.sh"
build=$(mktemp -d)
trap 'rm -f "$build/check" "$build/manager" "$build/sender"; rmdir "$build"' EXIT
remote=/tmp/breath-gate-c2

source "$HOME/qnx800/qnxsdp-env.sh"
flags=(-Vgcc_ntox86_64 -std=gnu11 -Wall -Wextra -Werror)
qcc "${flags[@]}" -o "$build/check" "$probe/check.c"
qvm ssh "$guest" mkdir -p "$remote"

if [[ $mode == red ]]; then
    qvm put "$guest" "$build/check" "$remote"
    qvm ssh "$guest" "$remote/check"
    exit
fi

qcc "${flags[@]}" -o "$build/manager" "$probe/manager.c"
qcc "${flags[@]}" -o "$build/sender" "$probe/sender.c"
qvm put "$guest" "$build/check" "$build/manager" "$build/sender" "$probe/guest-check.sh" "$remote"
qvm sudo "$guest" sh "$remote/guest-check.sh" "$remote"
