#!/bin/sh
set -eu

cd "$1"
./manager &
manager=$!
cleanup() {
    kill "$manager" 2>/dev/null || :
    wait "$manager" 2>/dev/null || :
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM

tries=0
while [ ! -e /dev/beamprobe ]; do
    if ! kill -0 "$manager" 2>/dev/null || [ "$tries" -ge 5 ]; then
        echo 'FAIL: probe did not create /dev/beamprobe' >&2
        exit 1
    fi
    tries=$((tries + 1))
    sleep 1
done

./check
