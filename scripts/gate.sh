#!/usr/bin/env bash
set -uo pipefail
cd "$(dirname "$0")/.." || exit 1
root=$PWD

usage() {
    echo 'Usage: bash scripts/gate.sh [fixed export] [full export]'
    echo '       bash scripts/gate.sh --quick'
    echo '       bash scripts/gate.sh --full [full export]'
}

mode=gate
case ${1:-} in
    --help|-h) usage; exit 0 ;;
    --quick) mode=quick; shift ;;
    --full) mode=full; shift ;;
    -*) usage >&2; exit 2 ;;
esac
if (( $# > 2 )) || { [[ $mode == full ]] && (( $# > 1 )); } ||
    { [[ $mode == quick ]] && (( $# > 0 )); }; then
    usage >&2
    exit 2
fi
if [[ $mode != full ]]; then
    source tests/target/machine_pool.sh || exit 1
fi

fixed=$(realpath -m -- "${1:-build/respdb-gate}") || exit 1
if [[ $mode == full ]]; then
    dataset=$(realpath -m -- "${1:-build/respdb-all}") || exit 1
else
    dataset=$(realpath -m -- "${2:-build/respdb-all}") || exit 1
fi

reports=$(realpath -m -- "${BG_GATE_OUTPUT:-build/gate}") || exit 1
mkdir -p -- "$reports" || exit 1
report=$(mktemp -d "$reports/run.XXXXXX") || exit 1
work=$(mktemp -d) || exit 1
trap 'rm -r -- "$work"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

for path in Makefile include scripts sim src tests tools; do
    ln -s "$PWD/$path" "$work/$path" || exit 1
done
cd "$work" || exit 1
# The gate makes its own Python environment outside the repo (scripts/py-env.sh), so a fresh clone works.
if [[ $mode != quick ]]; then
    python=${BG_GATE_PYTHON:-$(bash scripts/py-env.sh)} || exit 1
    export BG_T8_PYTHON=${BG_T8_PYTHON:-$python}
fi
guest_prefix=${BG_GATE_GUEST_PREFIX:-breath-gate-$$}
rows=()
failures=0
skips=0

run_case() {
    local id=$1 what=$2 status rc
    shift 2
    printf 'Running %s. %s\n' "$id" "$what" >&2
    if "$@" >"$report/$id.log" 2>&1; then
        status=PASS
    else
        rc=$?
        status="FAIL ($rc)"
        failures=$((failures + 1))
        tail -n 8 "$report/$id.log" >&2
    fi
    rows+=("| $id | $what | $status | [$id.log]($id.log) |")
}

skip_case() {
    rows+=("| $1 | $2 | SKIP | $3 |")
    skips=$((skips + 1))
}

test_t2() {
    make -s build/host/test_t2 && build/host/test_t2
}

test_t6() {
    local predictor_log="$report/T6-host.log"
    PYTHON="$python" bash src/predictor/test_host.sh "$dataset" >"$predictor_log" 2>&1 ||
        { cat "$predictor_log"; return 1; }
    cat "$predictor_log"
    "$python" -B tests/target/test_equal_duty.py &&
        "$python" -B tests/target/equal_duty.py "$dataset" build/predictor.model build/host/equal_duty "$predictor_log" &&
        (source "$HOME/qnx800/qnxsdp-env.sh" &&
            BG_GUEST_NAME="$guest_prefix-5" bash src/predictor/test_guest.sh build/predictor.model)
}

test_t7() {
    local guest_test=src/gate/qnx/timing_guest.sh runner="$work/timing_guest.sh"
    make -s build/host/bg-timing-report && bash src/console/timing_t7.sh || return 1
    # Run the package script with this worker's guest name in place of its fixed name.
    sed '/^export BG_GUEST_NAME=[[:alnum:]-]*$/d' "$guest_test" >"$runner" &&
        BG_GUEST_NAME="$guest_prefix-7" bash -c 'source "$1"' "$guest_test" "$runner"
}

full_replay() {
    gcc -std=gnu11 -O2 -Wall -Wextra -Werror -Iinclude -Isrc/gate/core -Isrc/tracker \
        tests/target/full_replay.c src/gate/core/gate_core.c src/tracker/trace.c -lm -o ./full_replay &&
        "$python" -B tests/target/full_replay.py "$dataset" "$work/full_replay"
}

describe_paced_slice() {
    local path start open steps
    read -r path start open steps < <(sed -nE \
        's@^T4: (traces/[0-9]+\.txt), step ([0-9]+), 25 samples per second, 60 seconds, ([0-9]+)/([0-9]+) open steps.*@\1 \2 \3 \4@p' \
        "$1") || return 1
    awk -v first="$start" -v steps="$steps" -v open="$open" '
        NR > first + 4 && NR <= first + 4 + steps {
            value = $1 + 0
            if (!seen || value < min) min = value
            if (!seen || value > max) max = value
            inside += (value >= -3 && value <= 3)
            ++seen
        }
        END {
            if (seen != steps) exit 1
            printf "T4: The paced planning trace ranged from %.3f to %.3f mm. ", min, max
            printf "%d of %d samples were inside the default window of minus 3 to plus 3 mm. ", inside, seen
            printf "The beam opened for %d steps.\n", open
        }' "$fixed/$path"
}

test_t4() {
    local replay_log="$report/T4-replay.log"
    BG_GUEST_NAME="$guest_prefix-3" bash src/gate/qnx/t4.sh "$fixed" >"$replay_log" 2>&1 ||
        { cat "$replay_log"; return 1; }
    cat "$replay_log"
    describe_paced_slice "$replay_log"
}

if [[ $mode == full ]]; then
    if [[ -r $dataset/signals.tsv && -r $dataset/split.tsv ]]; then
        run_case Full "Every held out trace at its recorded rate on the host" full_replay
    else
        skip_case Full "Every held out trace at its recorded rate on the host" "Missing full export."
    fi
else
    if [[ $mode == gate ]]; then
        run_case T1 "Window edges and interlocks" make -s test-t1
        run_case T2 "Patient dose inside and outside" test_t2
    fi
    run_case S0 "One reading and an expiring permit" env BG_GUEST_NAME="$guest_prefix-1" bash tests/target/s0_skeleton.sh
    run_case T3 "Permit close and expiry" bash src/beam/t3.sh "$guest_prefix-2"
    if [[ $mode == gate ]]; then
        if [[ -r $fixed/gate.tsv ]]; then
            run_case T4 "Fixed set of 200 traces" test_t4
        else
            skip_case T4 "Fixed set of 200 traces" "Missing fixed export."
        fi
    fi
    run_case T5 "Fault holds and journal" env BG_GUEST_NAME="$guest_prefix-4" bash tests/target/t5.sh
    if [[ $mode == gate ]]; then
        if [[ -r $dataset/signals.tsv && -r $dataset/split.tsv ]]; then
            run_case T6 "Prediction and equal inside time" test_t6
        else
            skip_case T6 "Prediction and equal inside time" "Missing full export."
        fi
        run_case T7 "Controller timing report on the host and guest" test_t7
        run_case T8 "Console pages in a hidden browser" env BG_GUEST_NAME="$guest_prefix-6" bash src/console/test_guest.sh
    fi
    run_case T9 "Priority under load, dropped abilities and rc start" bash src/beam/t9.sh "$guest_prefix-9"
    if [[ $mode == gate ]]; then
        if [[ -r $dataset/signals.tsv && -r $dataset/split.tsv ]]; then
            run_case T10 "Trained predictor on a guest with unchanged gate code" \
                env BG_T10_SOURCE_ROOT="$root" BG_T10_PYTHON="$python" \
                bash tests/target/t10.sh "$dataset" "${BG_T10_GUEST_NAME:-$guest_prefix-10}"
            run_case T11 "Beam holds through predictor pause and loss" env BG_T11_PYTHON="$python" \
                timeout -k 30 1200 bash tests/target/t11.sh "$dataset"
        else
            skip_case T10 "Trained predictor on a guest with unchanged gate code" "Missing full export."
            skip_case T11 "Beam holds through predictor pause and loss" "Missing full export."
        fi
    fi
    run_case T12 "Stack startup and permission policy" timeout -k 30 1200 \
        bash tests/target/t12.sh "$guest_prefix-12"
fi

{
    printf '# Exhale Gate checks\n\n'
    printf '| Test | Check | Result | Log |\n'
    printf '| --- | --- | --- | --- |\n'
    printf '%s\n' "${rows[@]}" | LC_ALL=C sort -t '|' -k2,2V
    printf '\n%d failed and %d skipped out of %d rows.\n' "$failures" "$skips" "${#rows[@]}"
    if [[ $mode == quick ]]; then
        printf 'Quick set (%d of 13 rows).\n' "${#rows[@]}"
    fi
    for id in T4 T5 T6 T7 T9 T10 T11 T12 Full; do
        if [[ -f $report/$id.log ]]; then
            printf '\n'
            grep -E '^(T4: (.*60 seconds|200 real traces|fast |The paced planning)|T5 PASS|T6: (With |[0-9])|T7:|T9[: ]|T10: Journal:|T10 PASS|T11 \||T12:|Forecast parity:|Largest absolute error:|Full host replay:)' \
                "$report/$id.log" | sed 's/^/- /'
        fi
    done
    :
} | tee "$report/report.md" || exit 1
printf '\nReport saved to %s\n' "$report/report.md"
(( failures == 0 && skips == 0 ))
