#!/usr/bin/env bash
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
set -eo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
root=$PWD
mode=${1:-capture}
name=${BG_FILM_MACHINE:-l6-sol-a-film-1}
if [[ $# -gt 1 || ( $mode != check && $mode != capture ) ]]; then
    echo 'Usage: bash film/make.sh [capture|check]' >&2
    exit 2
fi
if [[ ! $name =~ ^l6-sol-[a-z]-film-[0-9]+$ ]]; then
    echo 'Use a machine name of the form l6-sol-X-film-N.' >&2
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
    rm -rf -- "$work"
    exit "$status"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
export PYTHONDONTWRITEBYTECODE=1

media=${BG_FILM_TOOLS:-}
if [[ -z $media ]] && {
    ! command -v ffmpeg >/dev/null || ! command -v ffprobe >/dev/null ||
    ! command -v tesseract >/dev/null || ! python3 -c 'import PIL' 2>/dev/null
}; then
    media=$work/packages/usr
    mkdir "$work/download"
    (
        cd "$work/download"
        apt-get -s --no-install-recommends install ffmpeg tesseract-ocr tesseract-ocr-eng python3-pil |
            sed -n 's/^Inst \([^ ]*\).*/\1/p' > packages.txt
        xargs -r apt-get download < packages.txt
        for package in ./*.deb; do dpkg-deb -x "$package" "$work/packages"; done
    )
fi
if [[ -n $media ]]; then
    libs=$media/lib/x86_64-linux-gnu
    export PATH="$media/bin:$PATH"
    export LD_LIBRARY_PATH="$libs:$libs/blas:$libs/lapack${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
    export PYTHONPATH="$media/lib/python3/dist-packages${PYTHONPATH:+:$PYTHONPATH}"
    if [[ -d $media/share/tesseract-ocr/5/tessdata ]]; then
        export TESSDATA_PREFIX=$media/share/tesseract-ocr/5/tessdata
    fi
fi

if [[ $mode == check ]]; then
    python3 film/check.py | tee evidence/film/check-after.txt
    exit
fi

python=$(bash scripts/py-env.sh)
respdb_dir=${RESPDB_DIR:-$HOME/.cache/breath-gate-data}
respdb=$(bash scripts/fetch-respdb.sh "$respdb_dir")
database=$(sed -n 's/^Verified [a-f0-9]\{32\}  //p' <<< "$respdb")
[[ -f $database ]]
"$python" film/trace.py "$database" "$work"

patient=$(mktemp -d "$root/film/.patient.XXXXXX")
gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude -Isim/headless \
    film/steps.c sim/headless/patient.c -lm -o "$work/steps"
"$work/steps" < "$work/chest.txt" > "$patient/steps.csv"
engine=()
if [[ -n ${BG_FILM_ENGINE:-} ]]; then engine=(--engine "$(wslpath -w "$BG_FILM_ENGINE")"); fi
"${BG_FILM_WINDOWS_PYTHON:-python.exe}" -B "$(wslpath -w "$root/film/patient.py")" \
    "$(wslpath -w "$patient")" "${engine[@]}"
echo 'PASS Patient view recorded 240 steps from a real breathing trace.'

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

deadline=$((SECONDS + 600))
until guest_up >"$work/guest-start.txt" 2>&1; do
    if ! grep -Eq 'limit reached: [0-9]+ machines are up' "$work/guest-start.txt" || ((SECONDS >= deadline)); then
        cat "$work/guest-start.txt" >&2
        exit 1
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
port=$(qvm info "$name" | sed -n 's/.* port8080=\([0-9]*\).*/\1/p')
[[ $port =~ ^[0-9]+$ ]]
url=http://127.0.0.1:$port
curl -fsS --retry 15 --retry-connrefused --max-time 2 "$url/state" >/dev/null
browser=()
if [[ -n ${BG_FILM_BROWSER:-} ]]; then browser=(--browser "$BG_FILM_BROWSER"); fi
"$python" -u film/capture.py "$url" "$name" "$work" "${browser[@]}"
guest_down

python3 film/render.py "$work" "$patient" "$work/film"
python3 film/check.py --output "$work/film" | tee "$work/film/check-after.txt"
mkdir -p evidence/film
cp -- "$work"/film/* evidence/film/
