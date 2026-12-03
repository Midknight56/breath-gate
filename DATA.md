# RespDB

RespDB is a public respiratory signal dataset. Its record lists 2,510 signals from 419 patients, at 25 and 66 samples per second.

Source data: [RespDB record](https://www.fdr.uni-hamburg.de/record/17691) · [Licence: CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)

## Fetch and inspect

From the project root, run the following in Bash. The script verifies the published MD5 checksum before making a download available. It prints the source link. The repository contains no copy of the database.

```bash
scripts/fetch-respdb.sh
python3 tools/respdb_tables.py data/raw/open_access_rpm_signals_master.db
```

Pass a directory as the first argument to select a download folder. Set `RESPDB_DIR` to reuse an existing copy. An explicit directory containing the file takes priority. A checksum mismatch stops the script and preserves the existing file.

| File | Bytes | MD5 |
| --- | ---: | --- |
| `open_access_rpm_signals_master.db` | 613515264 | `3cca57d393d5be55d803db70ade9c5b5` |

## Exports the gate reads

The gate reads two exports made from the verified file: a fixed set of 200 traces and the full set. Run these from the project root after the fetch above.

```bash
scripts/fetch-respdb.sh
python3 -m venv build/respdb-env
build/respdb-env/bin/pip install pandas==2.2.3
db=data/raw/open_access_rpm_signals_master.db
build/respdb-env/bin/python tools/respdb_tables.py export "$db" build/respdb-gate
build/respdb-env/bin/python tools/respdb_tables.py export "$db" build/respdb-all --all
```

## Rows in the verified file

| Table | Rows |
| --- | ---: |
| binshifting | 0 |
| deeplearningdataset | 2510 |
| dosemod | 0 |
| gatinglimits | 0 |
| patient | 418 |
| phasebins | 0 |
| researchnumber | 484 |
| respiratorymotionpredictioncurve | 0 |
| respiratorymotionpredictionresults | 0 |
| respiratorystats | 2511 |
| respphase | 0 |
| signal | 2511 |

All 12 user tables are shown. These are raw row counts. The published cohort totals come from the authors. Package `2-C` must check patient identifiers and usable signals before writing the split. The reader opens the file in read only mode.
