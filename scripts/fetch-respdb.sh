#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/.."
if [ "$#" -gt 1 ]; then echo "Usage: scripts/fetch-respdb.sh [directory]" >&2; exit 2; fi
name=open_access_rpm_signals_master.db
expected=3cca57d393d5be55d803db70ade9c5b5
directory=${1:-${RESPDB_DIR:-data/raw}}
if [ ! -f "$directory/$name" ] && [ -n "${RESPDB_DIR:-}" ] && [ -f "$RESPDB_DIR/$name" ]; then
    directory=$RESPDB_DIR
fi
mkdir -p -- "$directory"
# Lock the directory itself so shared copies need no lock file.
exec 9<"$directory"
flock -x 9
file=$directory/$name
verify() {
    local sum
    sum=$(md5sum <"$1")
    if [ "${sum%% *}" != "$expected" ]; then
        echo "RespDB checksum mismatch: $1" >&2
        return 1
    fi
}
if [ -e "$file" ]; then
    verify "$file"
else
    part=$(mktemp "$directory/.respdb.XXXXXX")
    trap 'rm -f -- "$part"' EXIT
    curl --fail --location --retry 3 --output "$part" \
        "https://www.fdr.uni-hamburg.de/record/17691/files/$name?download=1"
    verify "$part"
    mv -- "$part" "$file"
fi
printf 'Verified %s  %s\n' "$expected" "$file"
echo 'RespDB, Wimmert, Madesta, Gauer and Werner (2024). DOI 10.25592/uhhfdm.17691. CC BY 4.0.'
echo 'Wimmert et al., Medical Physics (2024). DOI 10.1002/mp.17038.'
