#!/usr/bin/env bash
set -eo pipefail
cd "$(dirname "$0")/../../.."
source "$HOME/qnx800/qnxsdp-env.sh"

export BG_GUEST_NAME=breath-gate-g4-2
source scripts/lib/guest.sh
scratch=$(mktemp -d)
trap 'guest_down; rm -rf -- "$scratch"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

for path in Makefile src include sim tests; do ln -s "$PWD/$path" "$scratch/$path"; done
make -s -C "$scratch" build/qnx/{bg-timing-trace,bg-timing-report,beam,gate-core,bg-console}
qcc -Vgcc_ntox86_64 -std=gnu11 -O2 -Wall -Wextra -Werror -Iinclude \
    src/console/test_input.c -o "$scratch/timing-reader"

deadline=$((SECONDS + 3600))
until guest_up >"$scratch/guest.log" 2>&1; do
    if ! grep -Fq 'limit reached: 10 machines are up' "$scratch/guest.log"; then
        cat "$scratch/guest.log" >&2
        exit 1
    fi
    if ((SECONDS >= deadline)); then
        cat "$scratch/guest.log" >&2
        exit 1
    fi
    sleep 30
done

guest_put "$scratch"/build/qnx/{bg-timing-trace,bg-timing-report,beam,gate-core,bg-console} \
    "$scratch/timing-reader" src/console/web/report.html /tmp
guest_run 'chmod 755 /tmp/bg-timing-trace /tmp/bg-timing-report /tmp/beam /tmp/gate-core /tmp/bg-console /tmp/timing-reader'
guest_root '/tmp/beam </dev/null >/tmp/timing-beam.log 2>&1 &'
guest_run 'waitfor /dev/beam 10'
guest_run 'umask 022
    BG_JOURNAL=/tmp/timing-journal.csv /tmp/gate-core </dev/null >/tmp/timing-gate.log 2>&1 &
    waitfor /dev/name/local/breath-gate 10'
guest_run 'set -e
    /tmp/bg-timing-trace /tmp/timing-expected.csv
    /tmp/bg-timing-report /tmp/timing-expected.csv /tmp/timing-journal.csv /tmp/timing-report.html
    chmod 644 /tmp/timing-report.html'
guest_root '/tmp/timing-reader --as-reader /tmp/bg-console 0.0.0.0 8080 /tmp /tmp/timing-journal.csv /tmp/timing-report.html </dev/null >/tmp/timing-console.log 2>&1 &'

port=$(qvm info "$guest_name" | sed -n 's/.* port8080=\([0-9]*\).*/\1/p')
[[ -n $port ]]
base="http://127.0.0.1:$port"
for ((attempt=0; attempt<30; ++attempt)); do
    if curl --silent --fail --max-time 1 "$base/report" >"$scratch/report.html"; then break; fi
    sleep 1
done
curl --silent --show-error --fail --max-time 2 "$base/timing" >"$scratch/page.html"
grep -Fq 'src="/report"' "$scratch/page.html"
grep -Fq '100 ms reference' "$scratch/report.html"
grep -Fq '<td>Beam on</td>' "$scratch/report.html"
grep -Fq '<td>Beam off</td>' "$scratch/report.html"
grep -Fq 'Transitions checked: 2' "$scratch/report.html"
grep -Fq 'Overall: Pass' "$scratch/report.html"
sed -n 's/^<p>\(Largest absolute error: .*\)<\/p>$/\1/p' "$scratch/report.html"
guest_down
echo 'T7: the console served a passing 100 ms report for both controller transitions'
