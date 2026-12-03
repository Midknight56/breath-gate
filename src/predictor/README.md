# Breath predictor

The predictor fits a straight line to recent chest positions. It extends the
line to the sample time plus the configured delay. Training picks how many
samples to use. The runner sends a time stamped proposal. The gate still
decides whether to permit the beam.

## Build and test

Run these commands in Ubuntu 24.04 from the project root.

```bash
python3 -m venv build/predictor-env
build/predictor-env/bin/pip install numpy==1.26.4 pandas==2.2.3
db=/mnt/d/Projects/qnx-entries/_data/respdb/open_access_rpm_signals_master.db
build/predictor-env/bin/python tools/respdb_tables.py export "$db" build/predictor-data --all
bash src/predictor/test_host.sh build/predictor-data
source ~/qnx800/qnxsdp-env.sh
bash src/predictor/test_guest.sh build/predictor.model
```

The export needs a new folder. The host test writes the model under
`build/`. The guest uses that file and sends synthetic samples to check
message fields and late sample handling. `make test` runs the small
checks without RespDB. `make qnx` builds `build/qnx/breath-predictor`.

On the guest, start `breath-predictor model_file`. Send the gate its
original `BG_MSG_SAMPLE` first. Give the predictor a copy with the same
sequence and capture time at the local name `breath-predictor`. Keep that
copy off the gate decision path. The runner accepts one sample stream and
sends `BG_MSG_PREDICTION` to `breath-gate`. It skips samples whose forecast
time has passed. The gate checks the sample number, age and window before
acting on any proposal. The guest test provides the sample stream and
proposal receiver. Connecting the normal tracker stream to the runner
belongs to lane integration.

## Why a straight line, and what a better model changes

The shipped predictor is a straight line fit, not a learned network. The
only trained value is the history length. We kept it because it has no
weights to validate, it is a few lines of C, and a wrong forecast is easy
to explain. The gate treats any forecast as a veto, so a poor forecast can
cost beam time but cannot open the beam outside the window.

A better model does change the result. `tools/predictor_compare.py` is a
host only check with a plain gate rule (no interlocks, so its totals differ
from T6). It fits a direct 12 step linear model on 32 past readings by
least squares, on the training patients only, and replays the 1,147 held
out traces. Output: [predictor-compare-after.txt](../../tools/predictor-compare-after.txt).

| Host compare, 1,147 held out traces | Straight line | Trained linear |
| --- | ---: | ---: |
| Median forecast error | 1.912 mm | 1.316 mm |
| Inside time, same window | 11,901.44 s | 18,247.80 s |
| Outside time at matched inside time | 13,403.52 s | 12,851.12 s |
| Signal 2466, outside time at matched inside time | 73.32 s | 30.40 s |

The biggest change is treatment speed: at the same window the trained
model keeps about 53 % more beam time inside. The predictor runner takes
any model that writes a time stamped proposal, so this swap needs no change
to the gate or the beam.

## T6 results

The training split had 166 patients and 718 signals. Training chose an
eight sample history from 8 through 32. The test split had 251 different
patients and 1,147 signals. The check replayed every test signal at 25
samples per second. Each pair used the same 480 ms beam delay and the
same seed, 20261202. The patient model used a scale of one and zero
tumour lag to isolate the beam delay. The window ran from the 5th to the
45th percentile of the first 20 seconds of each trace.

| Simulated beam time at a fixed dose rate | No prediction | Prediction on |
| --- | ---: | ---: |
| Inside the window | 18,736.16 s | 9,848.92 s |
| Outside the window | 17,507.04 s | 5,356.56 s |
| Outside share of all beam time | 48.30% | 35.23% |

The prediction acted as a veto. Outside time fell on 1,111 of the 1,114
signals with baseline outside time. Inside time fell too. The outside
share measures the change after accounting for less total beam time.

The separate forecast score follows the 480 ms setup from the
[benchmark paper](https://doi.org/10.1002/mp.17038). It uses 25 samples per
second, a 1 Hz cutoff to smooth the target, seeded noise and scaling from
the first 20 seconds. Scoring starts after that period. Each signal's
root mean square error is divided by the error from carrying forward
the current smoothed position. The median was 0.869. The spread of the
middle half was 0.245. The project split and trace spans differ from
the paper's.

[RespDB source](../../DATA.md).
