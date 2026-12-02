#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/../.."
mkdir -p build/host
fixture=$(mktemp -d build/host/data.XXXXXX)
db=$fixture/open_access_rpm_signals_master.db
trap 'rm -f -- "$db"; rmdir -- "$fixture"' EXIT
python3 - "$db" <<'PY'
import sqlite3
import sys
with sqlite3.connect(sys.argv[1]) as db:
    db.execute('CREATE TABLE "odd""name" (id INTEGER)')
    db.executemany('INSERT INTO "odd""name" VALUES (?)', [(1,), (2,)])
PY
rows=$(python3 tools/respdb_tables.py "$db")
[ "$rows" = $'table\trows\nodd"name\t2' ]
if python3 tools/respdb_tables.py "$fixture/missing.db" >/dev/null 2>&1; then exit 1; fi
[ ! -e "$fixture/missing.db" ]
before=$(md5sum "$db")
if RESPDB_DIR="$fixture" bash scripts/fetch-respdb.sh >/dev/null 2>&1; then exit 1; fi
[ "$before" = "$(md5sum "$db")" ]
echo "Data checks passed: counts, missing file, wrong checksum preserved"
