#!/usr/bin/env bash
set -eo pipefail
cd "$(dirname "$0")/../.."
source "$HOME/qnx800/qnxsdp-env.sh"
export BG_GUEST_NAME=${BG_GUEST_NAME:-breath-gate-g4-1}
source scripts/lib/guest.sh
trap guest_down EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

scratch=$(mktemp -d)
trap 'guest_down; rm -r -- "$scratch"' EXIT
for path in Makefile src include sim tests; do ln -s "$PWD/$path" "$scratch/$path"; done
make -C "$scratch" build/qnx/bg-console build/qnx/beam build/qnx/gate-core
qcc -Vgcc_ntox86_64 -std=gnu11 -O2 -Wall -Wextra -Werror -Iinclude \
    src/console/test_input.c -o "$scratch/t8-input"
printf '%s\n' '<h2>Controller timing test fixture</h2><p>100 ms reference</p>' > "$scratch/t8-report.html"

deadline=$((SECONDS + 3600))
until guest_up >"$scratch/guest.log" 2>&1; do
    case "$(cat "$scratch/guest.log")" in
        *"limit reached:"*" machines are up"*)
            ((SECONDS < deadline)) || exit 1
            sleep 30;;
        *) cat "$scratch/guest.log" >&2; exit 1;;
    esac
done

guest_put "$scratch"/build/qnx/{bg-console,beam,gate-core} "$scratch"/{t8-input,t8-report.html} src/console/web/* /tmp
guest_run 'chmod 755 /tmp/bg-console /tmp/beam /tmp/gate-core /tmp/t8-input; chmod 644 /tmp/*.html /tmp/ui.*'
guest_root '/tmp/beam </dev/null >/tmp/t8-beam.log 2>&1 &'
guest_run 'waitfor /dev/beam 10; umask 022; BG_JOURNAL=/tmp/t8-journal.csv /tmp/gate-core </dev/null >/tmp/t8-gate.log 2>&1 &'
guest_run 'waitfor /tmp/t8-journal.csv 10'
if writer_result=$(guest_run '/tmp/bg-console --check-access' 2>&1); then
    echo "T8 writer account unexpectedly accepted" >&2
    exit 1
fi
[[ "$writer_result" == "Console needs a separate unprivileged account" ]]
echo "PASS console refused the beam writer account"
guest_root '/tmp/t8-input --as-reader /tmp/bg-console --check-access'
guest_root '/tmp/t8-input --as-reader /tmp/bg-console 0.0.0.0 8080 /tmp /tmp/t8-journal.csv /tmp/t8-report.html </dev/null >/tmp/t8-console.log 2>&1 &'

port=$(qvm info "$guest_name" | sed -n 's/.* port8080=\([0-9]*\).*/\1/p')
base="http://127.0.0.1:$port"
for ((attempt=0; attempt<30; ++attempt)); do
    if curl --silent --fail --max-time 1 "$base/state" >/dev/null; then break; fi
    sleep 1
done
if ! curl --silent --show-error --fail --max-time 2 "$base/state" >/dev/null; then
    guest_run 'cat /tmp/t8-console.log'
    exit 1
fi
guest_run '(sleep 7; /tmp/t8-input 400 --curve; sleep 7; slay gate-core) </dev/null >/tmp/t8-input.log 2>&1 &'
"${BG_T8_PYTHON:-python3}" src/console/test_t8.py "$base" 400
