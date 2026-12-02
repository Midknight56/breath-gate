# RespDB

RespDB is a respiratory signal dataset by Lukas Wimmert, Frederic Madesta, Tobias Gauer and Rene Werner, published in 2024. The authors describe 2,510 signals from 419 patients. Their record gives sample rates of 25 and 66 Hz. The original data carries the Creative Commons Attribution 4.0 licence. [Dataset](https://doi.org/10.25592/uhhfdm.17691) · [Licence](https://creativecommons.org/licenses/by/4.0/)

Also cite Lukas Wimmert, Maximilian Nielsen, Frederic Madesta, Tobias Gauer, Christian Hofmann and Rene Werner. Their paper on respiratory signal predictors appeared in *Medical Physics* in 2024. [Paper](https://doi.org/10.1002/mp.17038)

## Fetch and inspect

From the project root, run the following in Bash. The script verifies the published MD5 checksum before making a download available. It prints both credits. The repository contains no copy of the database.

```bash
scripts/fetch-respdb.sh
python3 tools/respdb_tables.py data/raw/open_access_rpm_signals_master.db
```

Pass a directory as the first argument to select a download folder. Set `RESPDB_DIR` to reuse an existing copy. An explicit directory containing the file takes priority. A checksum mismatch stops the script and preserves the existing file.

| File | Bytes | MD5 |
| --- | ---: | --- |
| `open_access_rpm_signals_master.db` | 613515264 | `3cca57d393d5be55d803db70ade9c5b5` |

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
