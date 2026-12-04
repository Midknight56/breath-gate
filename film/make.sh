#!/usr/bin/env bash
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
set -eo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
root=$PWD
mode=${1:-capture}
name=${BG_FILM_MACHINE:-breath-gate-g1-film-1}
if [[ $# -gt 1 || ( $mode != check && $mode != capture ) ]]; then
    echo 'Usage: bash film/make.sh [capture|check]' >&2
    exit 2
fi
if [[ ! $name =~ ^breath-gate-g[0-9]+-film-[0-9]+$ ]]; then
    echo 'Use a machine name of the form breath-gate-gN-film-N.' >&2
    exit 2
fi

work=$(mktemp -d -t breath-film.XXXXXX)
patient=
cleanup() {
    local status=$?
    trap - EXIT
    if declare -F guest_down >/dev/null; then
        guest_down || status=1
    fi
    if [[ -n $patient ]]; then rm -rf -- "$patient"; fi
    # BG_FILM_KEEP=1 keeps the work folder so a failed check can be read.
    if [[ -n ${BG_FILM_KEEP:-} && $status -ne 0 ]]; then echo "Film work kept: $work" >&2; else rm -rf -- "$work"; fi
    exit "$status"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
export PYTHONDONTWRITEBYTECODE=1

for program in ffmpeg ffprobe tesseract; do
    command -v "$program" >/dev/null || { echo "Install $program in Ubuntu." >&2; exit 1; }
done

if [[ $mode == check ]]; then
    python3 film/check.py | tee evidence/film/check-after.txt
    exit
fi
python3 -c 'import PIL' || { echo 'Install python3-pil in Ubuntu.' >&2; exit 1; }

python=$(bash scripts/py-env.sh)
respdb_dir=${RESPDB_DIR:-$HOME/.cache/breath-gate-data}
respdb=$(bash scripts/fetch-respdb.sh "$respdb_dir")
database=$(sed -n 's/^Verified [a-f0-9]\{32\}  //p' <<< "$respdb")
[[ -f $database ]]
"$python" film/trace.py "$database" "$work"

patient=$(mktemp -d "$root/film/.patient.XXXXXX")
source "$HOME/qnx800/qnxsdp-env.sh"
export BG_GUEST_NAME=$name
export BG_GUEST_BACKEND=auto
source scripts/lib/guest.sh
mkdir "$work/guest"
for path in Makefile src include sim tests; do ln -s "$root/$path" "$work/guest/$path"; done
make -s -C "$work/guest" build/qnx/bg-console build/qnx/beam build/qnx/gate-core build/qnx/tracker-in
qcc -Vgcc_ntox86_64 -std=gnu11 -O2 -Wall -Wextra -Werror -Iinclude \
    src/console/test_input.c -o "$work/reader"
printf '%s\n' '<h2>Controller timing report</h2>' > "$work/report.html"

start_capture_guest() {
    guest_name=$1
    local deadline=$((SECONDS + 600)) port
    until guest_up >"$work/guest-start.txt" 2>&1; do
        if ! grep -Eq 'limit reached: [0-9]+ machines are up' "$work/guest-start.txt" || ((SECONDS >= deadline)); then
            cat "$work/guest-start.txt" >&2
            return 1
        fi
        echo 'Waiting for a guest slot.'
        sleep 10
    done
    guest_put "$work"/guest/build/qnx/{bg-console,beam,gate-core,tracker-in} \
        "$work"/{reader,report.html,console-trace.txt} src/console/web/* /tmp
    guest_run 'chmod 755 /tmp/bg-console /tmp/beam /tmp/gate-core /tmp/tracker-in /tmp/reader;
        chmod 644 /tmp/*.html /tmp/ui.*'
    guest_root '/tmp/beam </dev/null >/tmp/film-beam.log 2>&1 &'
    guest_run 'waitfor /dev/beam 10; umask 022;
        BG_JOURNAL=/tmp/film-journal.csv /tmp/gate-core </dev/null >/tmp/film-gate.log 2>&1 &'
    guest_run 'waitfor /tmp/film-journal.csv 10'
    guest_root '/tmp/reader --as-reader /tmp/bg-console 0.0.0.0 8080 /tmp /tmp/film-journal.csv /tmp/report.html </dev/null >/tmp/film-console.log 2>&1 &'
    port=$(qvm info "$guest_name" | sed -n 's/.* port8080=\([0-9]*\).*/\1/p')
    [[ $port =~ ^[0-9]+$ ]]
    url=http://127.0.0.1:$port
    curl -fsS --retry 15 --retry-connrefused --max-time 2 "$url/state" >/dev/null
}

start_capture_guest "$name"
export BG_FILM_SHELL=$(cat <<'COMMAND'
env ENV=/dev/null PS1='QNX $ ' /bin/sh -iv <<'INPUT'
uname -sr
exit
INPUT
COMMAND
)
export BG_FILM_SESSION='qvm ssh "$BG_GUEST_NAME" -tt "$BG_FILM_SHELL"'
script -q -e -E never -m classic -T "$work/terminal.time" \
    -c 'bash -c "$BG_FILM_SESSION"' "$work/terminal.log" </dev/null >/dev/null
guest_run '/tmp/tracker-in --trace /tmp/console-trace.txt </dev/null >/tmp/film-tracker.log 2>&1 &'
python3 -u film/live.py "$url" "$patient" "$work/live-beam.json"
guest_down
echo 'PASS Recorded one fresh controller reading for every patient frame.'

console_name=${name%-*}-$((10#${name##*-} + 1))
start_capture_guest "$console_name"
browser=()
if [[ -n ${BG_FILM_BROWSER:-} ]]; then browser=(--browser "$BG_FILM_BROWSER"); fi
"$python" -u film/capture.py "$url" "$console_name" "$work" "${browser[@]}"
guest_down

engine=()
if [[ -n ${BG_FILM_ENGINE:-} ]]; then engine=(--engine "$(wslpath -w "$BG_FILM_ENGINE")"); fi
"${BG_FILM_WINDOWS_PYTHON:-python.exe}" -B "$(wslpath -w "$root/film/patient.py")" \
    "$(wslpath -w "$patient")" "${engine[@]}"

# Record the terminal of a real gate run on a clean clone of this commit for clip 05.
git -c safe.directory='*' clone -q "$root" "$work/source"
(
    cd "$work/source"
    bash scripts/build.sh >"$work/gate-build.txt" 2>&1
    export BG_GATE_GUEST_PREFIX=${name%-film-*}-fgate
    # On a shared PC, BG_FILM_GATE_RUNNER can name a command that runs this one step under a timing lock.
    ${BG_FILM_GATE_RUNNER:-} script -q -e -E never -m classic -T "$work/gate.time" \
        -c "bash scripts/gate.sh '${BG_FILM_GATE_FIXED:-$root/build/respdb-gate}' '${BG_FILM_GATE_ALL:-$root/build/respdb-all}'" \
        "$work/gate.log" </dev/null >/dev/null
)
cp "$work"/source/build/gate/*/report.md "$work/gate-report.md"
echo "PASS Gate run recorded at $(git -C "$work/source" rev-parse --short HEAD): $(grep -o '[0-9]* failed and [0-9]* skipped out of [0-9]* rows' "$work/gate-report.md")"

python3 film/render.py "$work" "$patient" "$work/film"
python3 film/check.py --output "$work/film" | tee "$work/film/check-after.txt"
mkdir -p evidence/film
cp -- "$work"/film/* evidence/film/
cp -- "$work/gate-report.md" evidence/film/gate-run.md
rm -rf evidence/film/gate-logs && mkdir -p evidence/film/gate-logs
cp -- "$work"/source/build/gate/*/*.log evidence/film/gate-logs/
sed -i -E 's#\]\(((S0|T[0-9]+)\.log)\)#](gate-logs/\1)#' evidence/film/gate-run.md
# Replace the results card in clip 04 with the live two guest capture.
bash film/predict.sh

# One film that opens on the live console, captions burned in.
python3 -B film/join.py evidence/film
