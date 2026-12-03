# Exhale Gate

A research beam controller on QNX 8.0. It checks chest motion against a planned window and holds the simulated beam when a check fails.

## Judging criteria at a glance

**Technological Implementation.** A tracker, a controller, a predictor, a beam output and a console run as separate QNX processes that talk by messages. The beam output is a resource manager at `/dev/beam`. It opens the beam only while the controller keeps renewing a short permit. On our test setup (QNX 8.0 in the QEMU emulator), our beam device closed the beam by itself in 1,000 of 1,000 trials when the permit was not renewed. When the controller process is killed, the beam closes and the journal records why. A frozen sensor, a cough and a slow drift of the baseline each hold the beam. In 10,000 replay trials with old input, the beam opened 0 times. The whole test gate passed 9 of 9, three times in a row from clean copies. Check it: [beam output](src/beam/beam_main.c), [controller](src/gate/qnx/gate_main.c), [permit result](evidence/permit-expiry.md), [fault test](tests/target/t5-after.txt), [gate runs](evidence/gate-3-runs.md).

**Design.** The therapist console shows the live breathing curve with the window band, the beam lamp, the hold reason and the treatment progress. The physicist page sets the window and shows a timing report against the 100 ms quality limit. The console account cannot write to the beam. A 3D patient view shows the chest, the tumour, the target and the beam, frame by frame from the same model as the tests. Check it: [console test](src/console/t8-after.txt), [console server](src/console/server.c), [3D view](sim/view3d/README.md).

**Potential Impact.** We used 1,147 real breathing traces to test the timing of a simulated beam. With zero tumour lag, the share of beam time outside the modelled window went from 48.30 % with no prediction to 39.23 % with prediction at equal inside time. The beam output also closed by itself in the test where the controller stopped. [Prediction comparison](tools/predictor-compare-after.txt), [design](DESIGN.md), [sources](docs/research/README.md).

**Innovation & AI Creativity.** The predictor fits a straight line to the last 8 chest readings and extends it 480 ms ahead. Training picked the history length on 166 patients and testing used traces from 251 others. The forecast can hold the beam. The gate still checks the measured chest reading before issuing a permit. In a host replay with the T6 gate checks, a model fitted on the same training patients used 32 past readings and cut median forecast error from 1.912 mm to 1.316 mm. At the same window it gave 15,140.00 s inside against 9,848.92 s for the straight line. It also gave more time outside. At equal inside time, outside time was 11,310.24 s with the trained model and 12,097.40 s with the straight line, down from 17,507.04 s with no prediction. On signal 2466, the two models gave 31.00 s and 73.16 s outside at equal inside time. [Prediction test](tests/target/t6-equal-after.txt), [predictor](src/predictor/README.md), [model comparison](tools/predictor-compare-after.txt).

## In short

Exhale Gate checks chest readings and closes the simulated beam on tested faults. In a replay of 1,147 real breathing traces, it opened on 802,543 steps when the chest reading was inside the planned window. It opened on 0 steps when the reading was outside.

## Run it

Ubuntu 24.04 in WSL, the QNX SDP 8.0 kit for x86_64, and the QNX 8.0 quick start image for QEMU. Full steps: [BUILD.md](BUILD.md). The breathing data is fetched separately: [DATA.md](DATA.md). One command start after setup: `bash scripts/demo.sh` (one fresh QNX machine, the live console, Ctrl+C to stop).

```bash
source ~/qnx800/qnxsdp-env.sh
./scripts/build.sh
make test
bash scripts/gate.sh
```

The gate starts a fresh QNX test machine for each test, stops it after, and writes a table under `build/gate/`.

## Check it

| Claim | Where to look |
| --- | --- |
| Our beam device closes the permit by itself, 1,000 of 1,000 (QEMU) | `src/beam/t3-after.txt` |
| Killed controller, frozen sensor, cough and drift all hold the beam | `tests/target/t5-after.txt` |
| 0 openings with old input in 10,000 trials | `tests/target/t5-after.txt` |
| 0 steps opened outside the window in 1,147 traces | `tests/target/full-after.txt` |
| Outside beam time 17,507 s to 12,097 s at equal inside time | `tests/target/t6-equal-after.txt` |
| Simulated beam time at five tumour lags | [Lag sweep](tests/target/lag-sweep-after.txt) |
| Console pages, and the console account refused on the beam | `src/console/t8-after.txt` |
| Permit closes by itself, worded as our device's result | `evidence/permit-expiry.md` |
| A trained model against the straight line | `tools/predictor-compare-after.txt` |
| Gate 9 of 9, three runs in a row | `evidence/gate-3-runs.md` |

Try the permit pattern yourself in the [QNX codelab](codelab/markdown/permit-that-expires/permit-that-expires.md).

## Honest limits

- Research prototype, not a medical device. It has not run on a treatment machine or with a patient.
- It runs on QNX 8.0 in QEMU. The beam, the breathing sensor and the patient are simulated.
- The breathing traces are real recordings of a marker on the chest. The tumour follows them in a model with a set lag, not in measured tumour motion.
- With prediction and the same window, simulated beam time fell both inside and outside. Inside time fell from 18,736 s to 9,849 s. The equal inside time result widens the decision window by 0.50 mm on each edge and scores beam time against the original window.
- The predictor runs at a lower priority than the controller. A late prediction is ignored, so the beam waits.

Source data: [RespDB record](https://www.fdr.uni-hamburg.de/record/17691) · [Licence: CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)

## Licence

Apache 2.0. See [LICENSE](LICENSE).
