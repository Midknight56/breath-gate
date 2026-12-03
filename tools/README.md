# Exhale Gate trace export and replay

Use Ubuntu 24.04 from the project root. See [DATA.md](../DATA.md) for the source, licence and fetch script.

~~~bash
python3 -m venv build/respdb-env
build/respdb-env/bin/pip install pandas==2.2.3
db=data/raw/open_access_rpm_signals_master.db
build/respdb-env/bin/python tools/respdb_tables.py export "$db" build/respdb-gate
build/respdb-env/bin/python tools/respdb_tables.py export "$db" build/respdb-all --all
~~~

Set `db` to the path of the verified published database. Each command needs a fresh output directory. The exporter checks the published checksum before loading any saved tables from the database.

| File | Contents |
| --- | --- |
| `split.tsv` | One row per usable patient, with columns `patient` and `set`. |
| `signals.tsv` | All usable signals. Columns are `signal`, `patient`, `set`, `rate_hz`, `samples` and `path`. |
| `gate.tsv` | The fixed list of 200 test signals with the same columns. |
| `traces/` | One file per gate signal by default. With `--all`, this directory also includes every other usable signal. |

The tables use tabs and have header rows. Trace paths are relative to the output directory. Read `gate.tsv` for the gate check. Use the full export and `signals.tsv` for the predictor. Train on rows marked `train` and test on rows marked `test`.

The exporter keeps planning and treatment signals that link to a patient and are marked free of corruption. They must have at least two finite positions, ordered finite times and the expected median sample spacing. The cone beam scans have a stored rate near 15 and are excluded. The exporter keeps the original sample order and converts centimetres to millimetres. It replays planning at 25 and treatment at the nominal rate of 66. The stored treatment spacing is 15 ms.

The first 40% of patients in a stable hash order go to training. All remaining patients go to testing. This leaves more than 1,000 usable test signals. Within the test set, the exporter takes the first 100 signals per rate in a separate stable hash order.

On the guest, run `tracker-in --trace /path/to/signal.txt`. The tracker reads the whole file before sending. It rejects incomplete headers and invalid positions. The format has no sample count field, so a file that ends after a complete sample still forms a valid trace. The single position command `tracker-in 2` still works.

## Run the checks

~~~bash
make test
mkdir -p build/respdb-check
PYTHON=build/respdb-env/bin/python bash src/tracker/test_host.sh "$db" build/respdb-check
source ~/qnx800/qnxsdp-env.sh
make qnx build/qnx/tracker-check
BG_GUEST_NAME=breath-gate-g3-1 bash src/tracker/test_guest.sh build/respdb-check/dataset
~~~

Use an unused guest name. The guest check replays one whole signal per rate into a test receiver, checks the sample messages, and runs the original single sample check. It stops the guest on exit.
