#!/bin/sh
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
# Runs on the guest at priority 44: above the loop at 15 and the ssh shell, below the loop at 45.
# Usage: on -p 44 sh /tmp/t9-load.sh load|load-control JOURNAL
mode=$1 journal=$2
on -p 45 sh -c 'while :; do :; done' </dev/null >/dev/null 2>&1 &
high=$!
on -p 15 sh -c 'while :; do :; done' </dev/null >/dev/null 2>&1 &
low=$!
trap 'kill "$high" "$low" 2>/dev/null; wait "$high" "$low" 2>/dev/null' 0
trap 'exit 1' HUP INT TERM
check_load() {
    kill -0 "$high" "$low" 2>/dev/null || {
        echo "T9: a busy loop stopped early"
        exit 1
    }
}
sleep 1
check_load
echo "T9: busy loops running at priorities 45 and 15"
on -p 41 /tmp/beam-t3 "$mode" "$journal"
status=$?
check_load
exit "$status"
