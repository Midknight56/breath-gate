#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
scratch=$(mktemp -d)
trap 'rm -r -- "$scratch"' EXIT
export POOL_TEST_LOG="$scratch/calls"
export PATH="$scratch:$PATH"
export QVM_BIN="$scratch/qvm"
cat >"$scratch/qvm" <<'EOF'
#!/usr/bin/env bash
case "$*" in
    'up worker-1')
        if [[ ! -f $POOL_TEST_LOG ]]; then
            echo 'up' >>"$POOL_TEST_LOG"
            echo 'qvm: limit reached: 14 machines are up (max 14)' >&2
            exit 1
        fi
        echo 'started' ;;
    'up worker-2') echo 'qvm: invalid guest name' >&2; exit 17 ;;
    'up worker-3') echo 'qvm: limit reached: 20 machines are up (max 20)' >&2; exit 1 ;;
    'up worker-4')
        n=$(grep -c '^boot4$' "$POOL_TEST_LOG" || true)
        echo 'boot4' >>"$POOL_TEST_LOG"
        if [[ $n -lt 1 ]]; then
            echo 'qvm: worker-4 did not answer ssh in 180 s (console: x)' >&2
            exit 1
        fi
        echo 'started' ;;
    'up worker-5') echo 'boot5' >>"$POOL_TEST_LOG"; echo 'qvm: worker-5 did not answer ssh in 180 s' >&2; exit 1 ;;
    'down worker-4'|'down worker-5') echo "${*}" >>"$POOL_TEST_LOG" ;;
    'info worker-1') echo 'guest info' ;;
    *) exit 2 ;;
esac
EOF
chmod +x "$scratch/qvm"

sleep() {
    [[ $1 == 30 ]] || return 2
    echo "wait $1" >>"$POOL_TEST_LOG"
    if [[ ${POOL_TEST_TIMEOUT:-} ]]; then SECONDS=$((SECONDS + 3600)); fi
}
export -f sleep

source tests/target/machine_pool.sh
[[ $(bash -c 'qvm up worker-1') == started ]]
[[ $(qvm info worker-1) == 'guest info' ]]
[[ $(cat "$POOL_TEST_LOG") == $'up\nwait 30' ]]

status=0
qvm up worker-2 >"$scratch/error" 2>&1 || status=$?
[[ $status == 17 && $(cat "$scratch/error") == 'qvm: invalid guest name' ]]
[[ $(cat "$POOL_TEST_LOG") == $'up\nwait 30' ]]

POOL_TEST_TIMEOUT=1
status=0
qvm up worker-3 >"$scratch/error" 2>&1 || status=$?
[[ $status == 1 && $(cat "$scratch/error") == *'20 machines are up'* ]]
[[ $(cat "$POOL_TEST_LOG") == $'up\nwait 30\nwait 30' ]]

# A machine that boots but never answers ssh (a slow start on a busy PC) is stopped and started again, at most 3 tries.
unset POOL_TEST_TIMEOUT
: >"$POOL_TEST_LOG"
[[ $(qvm up worker-4 2>/dev/null) == started ]]
[[ $(cat "$POOL_TEST_LOG") == $'boot4
down worker-4
boot4' ]]
: >"$POOL_TEST_LOG"
status=0
qvm up worker-5 >"$scratch/error" 2>&1 || status=$?
[[ $status == 1 && $(grep -c '^boot5$' "$POOL_TEST_LOG") == 3 && $(grep -c '^down worker-5$' "$POOL_TEST_LOG") == 3 ]]
echo 'PASS: pool cap retries, other errors, one hour cutoff, and slow boot retries'
