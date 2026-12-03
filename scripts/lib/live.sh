#!/usr/bin/env bash
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
# Shared steps for a live guest: build the programs, make the trace and predictor file,
# and start beam, controller, optional predictor and console on one fresh guest.
# The caller sets: root (repo folder) and work (an empty temporary folder).

live_prepare_trace() {
    local database=$1 rate=66 history
    if [[ ${BG_LIVE_MODEL:-} == trained ]]; then
        # The trained weights expect 40 ms between readings.
        rate=25
        cp "$root/src/predictor/linear.model" "$work/predictor.model"
    else
        history=$(sed -n 's/.*history \([0-9]*\), 480 ms.*/\1/p' "$root/src/predictor/t6-after.txt")
        [[ $history =~ ^[0-9]+$ ]]
        printf 'BG_PREDICTOR_0.1 480 %s\n' "$history" > "$work/predictor.model"
    fi
    "$python" "$root/film/trace.py" "$database" "$work" --rate "$rate"
}

live_prepare() {
    python=$(bash "$root/scripts/py-env.sh")
    local respdb database
    respdb=$(bash "$root/scripts/fetch-respdb.sh" "${RESPDB_DIR:-$HOME/.cache/breath-gate-data}")
    database=$(sed -n 's/^Verified [a-f0-9]\{32\}  //p' <<< "$respdb")
    live_prepare_trace "$database"

    source "$HOME/qnx800/qnxsdp-env.sh"
    source "$root/scripts/lib/qvm.sh"
    mkdir "$work/guest"
    local path
    for path in Makefile src include sim tests; do ln -s "$root/$path" "$work/guest/$path"; done
    make -s -C "$work/guest" build/qnx/bg-console build/qnx/beam build/qnx/gate-core \
        build/qnx/tracker-in build/qnx/breath-predictor
    qcc -Vgcc_ntox86_64 -std=gnu11 -O2 -Wall -Wextra -Werror -I"$root/include" \
        "$root/src/console/test_input.c" -o "$work/reader"
    printf '%s\n' '<h2>Controller timing report</h2>' > "$work/report.html"
}

# live_start NAME off|on  -> prints the console address on this host.
live_start() {
    local name=$1 arm=$2 deadline=$((SECONDS + 600)) port gate_args=
    until qvm up "$name" >"$work/$name-start.txt" 2>&1; do
        if ! grep -Eq 'limit reached' "$work/$name-start.txt" || ((SECONDS >= deadline)); then
            cat "$work/$name-start.txt" >&2
            return 1
        fi
        sleep 10
    done
    qvm put "$name" "$work"/guest/build/qnx/{bg-console,beam,gate-core,tracker-in,breath-predictor} \
        "$work"/{reader,report.html,console-trace.txt,predictor.model} "$root"/src/console/web/* /tmp >/dev/null
    qvm ssh "$name" 'chmod 755 /tmp/bg-console /tmp/beam /tmp/gate-core /tmp/tracker-in /tmp/breath-predictor /tmp/reader;
        chmod 644 /tmp/*.html /tmp/ui.* /tmp/predictor.model'
    qvm sudo "$name" '/tmp/beam </dev/null >/tmp/film-beam.log 2>&1 &'
    [[ $arm == on ]] && gate_args=--require-prediction
    qvm ssh "$name" "waitfor /dev/beam 10; umask 022;
        BG_JOURNAL=/tmp/film-journal.csv /tmp/gate-core $gate_args </dev/null >/tmp/film-gate.log 2>&1 &"
    qvm ssh "$name" 'waitfor /tmp/film-journal.csv 10'
    if [[ $arm == on ]]; then
        qvm ssh "$name" '/tmp/breath-predictor /tmp/predictor.model </dev/null >/tmp/film-predictor.log 2>&1 &
            waitfor /dev/name/local/breath-predictor 10'
    fi
    qvm sudo "$name" '/tmp/reader --as-reader /tmp/bg-console 0.0.0.0 8080 /tmp /tmp/film-journal.csv /tmp/report.html </dev/null >/tmp/film-console.log 2>&1 &'
    port=$(qvm info "$name" | sed -n 's/.* port8080=\([0-9]*\).*/\1/p')
    [[ $port =~ ^[0-9]+$ ]]
    curl -fsS --retry 15 --retry-connrefused --max-time 2 "http://127.0.0.1:$port/state" >/dev/null
    echo "http://127.0.0.1:$port"
}
