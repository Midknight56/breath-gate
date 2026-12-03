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
sleep 1
echo "T9: busy loops running at priorities 45 and 15"
on -p 41 /tmp/beam-t3 "$mode" "$journal"
status=$?
kill "$high" "$low"
exit "$status"
