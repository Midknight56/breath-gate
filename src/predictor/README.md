# Breath predictor

The predictor sends a time stamped proposal from either a straight line fit
or a trained linear model. The gate decides whether to permit the beam.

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

The export needs a new folder. The host test writes `build/predictor.model`
and `build/linear.model`. It compares the C and Python forecasts and
replays both files with the C gate. The guest test above checks message
fields and late sample handling for the straight line. T10 runs the
trained model and tracker on one guest with a real trace.

```bash
bash tests/target/t10.sh build/predictor-data
```

`make test` runs the small checks without RespDB. `make qnx` builds
`build/qnx/breath-predictor`.

On the guest, start `breath-predictor model_file`. Send the gate its
original `BG_MSG_SAMPLE` first. Give the predictor a copy with the same
sequence and capture time at the local name `breath-predictor`. Keep that
copy off the gate decision path. The runner accepts one sample stream and
sends `BG_MSG_PREDICTION` to `breath-gate`. It skips samples whose forecast
time has passed. The gate checks the sample number, age and window before
acting on any proposal. Use `tracker-in --trace file --predictor` to feed
the same readings to both processes.

## Model files

`BG_PREDICTOR_0.1 480 8` selects the straight line fit with a 480 ms
delay and an eight reading history.

`BG_PREDICTOR_0.2 480 linear 32` selects the trained model. The header is
followed by 32 weights, oldest first. The forecast adds the weighted
differences from the latest reading to that latest reading. The fit has
no separate bias. The [exported weights](linear.model) expect 25 readings
per second. To write this model on its own, run
`train.py --linear dataset model_file` with the Python from
`scripts/py-env.sh`.

## Model comparison

`tools/predictor_compare.py` runs on the host with the same gate checks,
window and baseline as T6. It fits a linear model on the training patients
only. The model uses 32 past readings to forecast 12 steps ahead. The check
replays the 1,147 held out traces. [Comparison results](../../tools/predictor-compare-after.txt).

| Host compare, 1,147 held out traces | Straight line | Trained linear |
| --- | ---: | ---: |
| Median forecast error | 1.912 mm | 1.316 mm |
| Inside time, same window | 9,848.92 s | 15,140.00 s |
| Outside time, same window | 5,356.56 s | 7,791.40 s |
| Outside time at 18,736.16 s inside | 12,097.40 s | 11,310.24 s |
| Signal 2466, outside time at matched inside time | 73.16 s | 31.00 s |

Without prediction, the replay gave 18,736.16 s inside and 17,507.04 s
outside. At the same window the trained model gave about 54 % more
simulated beam time inside than the straight line and more time outside
as well. At matched inside time it gave less outside time. The
[C replay](../../tests/target/trained-model-after.txt) matched the Python
totals. [T10](../../tests/target/t10-after.txt) ran the trained model on the
guest and verified the same gate source files.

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

## Tumour lag sweep

The host sweep keeps the 480 ms beam delay, forecast and window from T6.
It changes how far the simulated tumour follows behind the chest. The
zero lag row reproduces T6. When tumour lag equals beam delay, the model
scores each beam step at the same chest position that the gate checked.
[Lag sweep results](../../tests/target/lag-sweep-after.txt).

From Ubuntu with the existing Python environment and full RespDB export,
run the following after the host test above writes `build/predictor.model`.

```bash
python=$(bash scripts/py-env.sh)
gcc -std=gnu11 -O2 -Wall -Wextra -Werror -Iinclude -Isrc/gate/core \
    -Isrc/predictor -Isim/headless tests/target/equal_duty.c \
    src/gate/core/gate_core.c src/predictor/predictor.c sim/headless/patient.c \
    -lm -o build/host/equal_duty
"$python" -B tests/target/lag_sweep.py /home/qnx/l6-respdb/all build/predictor.model build/host/equal_duty
OPENBLAS_NUM_THREADS=1 "$python" -B tools/predictor_compare.py /home/qnx/l6-respdb/all build/predictor.model build/host/equal_duty
```

[RespDB source](../../DATA.md).
