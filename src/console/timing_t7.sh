#!/usr/bin/env bash
set -euo pipefail

repo=$(cd "$(dirname "$0")/../.." && pwd)
cd "$repo"
reporter=${1:-build/host/bg-timing-report}
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT

check_report() {
    if ! grep -Fq -- "$1" "$scratch/report.html"; then
        printf 'T7: missing report text: %s\n' "$1" >&2
        exit 1
    fi
}

cat >"$scratch/expected.csv" <<'EOF'
1000000000,1
1500000000,0
2000000000,1
2500000000,0
EOF
cat >"$scratch/journal.csv" <<'EOF'
975500000,1,0
1600000000,0,2
2000000000,1,0
2500000001,0,2
EOF

if [[ ! -x $reporter ]]; then
    echo 'T7: timing reporter is missing' >&2
    exit 1
fi

"$reporter" "$scratch/expected.csv" "$scratch/journal.csv" "$scratch/report.html"
check_report '<!doctype html>'
check_report '<th scope="col">Error (ms)</th>'
check_report '<td>Beam on</td><td>-24.500000</td><td>Pass</td>'
check_report '<td>Beam off</td><td>+100.000000</td><td>Pass</td>'
check_report '<td>Beam on</td><td>0.000000</td><td>Pass</td>'
check_report '<td>Beam off</td><td>+0.000001</td><td>Pass</td>'
check_report 'Overall: Pass'
check_report 'Largest absolute error: 100.000000 ms'

sed 's/^975500000,/899999999,/' "$scratch/journal.csv" >"$scratch/early.csv"
"$reporter" "$scratch/expected.csv" "$scratch/early.csv" "$scratch/report.html"
check_report '<td>Beam on</td><td>-100.000001</td><td>Fail</td>'
check_report 'Overall: Fail'

sed 's/^1600000000,/1600000001,/' "$scratch/journal.csv" >"$scratch/late.csv"
"$reporter" "$scratch/expected.csv" "$scratch/late.csv" "$scratch/report.html"
check_report '<td>Beam off</td><td>+100.000001</td><td>Fail</td>'
check_report 'Largest absolute error: 100.000001 ms'
check_report 'Overall: Fail'

reject() {
    rm -f -- "$scratch/rejected.html"
    if "$reporter" "$1" "$2" "$scratch/rejected.html" 2>"$scratch/error"; then
        echo 'T7: invalid input was accepted' >&2
        exit 1
    fi
    [[ -s $scratch/error && ! -e $scratch/rejected.html ]]
}

head -n 3 "$scratch/journal.csv" >"$scratch/short.csv"
reject "$scratch/expected.csv" "$scratch/short.csv"
cp "$scratch/journal.csv" "$scratch/extra.csv"
echo '2800000000,1,0' >>"$scratch/extra.csv"
reject "$scratch/expected.csv" "$scratch/extra.csv"
sed 's/,0,2$/,1,2/' "$scratch/journal.csv" >"$scratch/direction.csv"
reject "$scratch/expected.csv" "$scratch/direction.csv"
sed 's/^2000000000,/1400000000,/' "$scratch/journal.csv" >"$scratch/order.csv"
reject "$scratch/expected.csv" "$scratch/order.csv"
sed 's/^2000000000,/18446744073709551616,/' "$scratch/journal.csv" >"$scratch/overflow.csv"
reject "$scratch/expected.csv" "$scratch/overflow.csv"
: >"$scratch/empty.csv"
reject "$scratch/empty.csv" "$scratch/empty.csv"

echo 'T7: signed milliseconds, inclusive 100 ms limit and invalid input checks passed'
