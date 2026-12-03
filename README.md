# Exhale Gate

A radiotherapy beam controller on QNX 8.0 that lets the beam fire only while a breathing tumour is inside its planned window, and holds the beam the moment the breath, the sensor or the software is not right.

## Judging criteria at a glance

**Technological Implementation.** A tracker, a controller, a predictor, a beam output and a console run as separate QNX processes that talk by messages. The beam output is a resource manager at `/dev/beam`. It opens the beam only while the controller keeps renewing a short permit. On our test setup (QNX 8.0 in the QEMU emulator), our beam device closed the beam by itself in 1,000 of 1,000 trials when the permit was not renewed. When the controller process is killed, the beam closes and the journal records why. A frozen sensor, a cough and a slow drift of the baseline each hold the beam. In 10,000 replay trials with old input, the beam opened 0 times. Once, in 5,640 trials under load, a permit closed late: the beam device ran at the priority of its last client. Now every process runs at a fixed, named priority (beam 50, controller 40, predictor 15), the beam's channel keeps 50 whoever sends to it, and the beam drops and locks the powers it does not need after start. With busy loops running above the controller, it closed 200 of 200 permits on time; the same code built the old way closed 100 of 200. The whole test gate passed 9 of 9, three times in a row from clean copies. Check it: [beam output](src/beam/beam_main.c), [controller](src/gate/qnx/gate_main.c), [permit result](evidence/permit-expiry.md), [fault test](tests/target/t5-after.txt), [priority under load](src/beam/t9-after.txt), [start script](src/rc/breath-gate.rc), [gate runs](evidence/gate-3-runs.md).

**Design.** The therapist console shows the live breathing curve with the window band, the beam lamp, the hold reason and the treatment progress. The physicist page sets the window and shows a timing report against the 100 ms quality limit. The console account cannot write to the beam. A 3D patient view shows the chest, the tumour, the target and the beam, frame by frame from the same model as the tests. Check it: [console test](src/console/t8-after.txt), [console server](src/console/server.c), [3D view](sim/view3d/README.md).

**Potential Impact.** Lung cancer is the most common cancer in the world: almost 2.5 million new cases in 2022 ([GLOBOCAN 2022](https://pubmed.ncbi.nlm.nih.gov/38572751/)). About half of all new cancer patients have a reason for external beam radiotherapy (48.3 % in [Barton and others, 2014](https://pubmed.ncbi.nlm.nih.gov/24833561/)). Lung tumours move with the breath: in the study shown by [AAPM Task Group 76](https://www.aapm.org/pubs/reports/RPT_91.pdf) (page 13), 78 % of tumour markers moved less than 1 cm and some more than 2 cm, and the report advises motion management when a tumour moves more than 5 mm. Each extra moment of beam outside the window puts dose into healthy tissue. Who it is for: the radiation therapist at the treatment machine in a lung cancer clinic. Without a gate, the beam has to cover the whole path the tumour moves through, so it also covers healthy lung. Exhale Gate gives that person a beam that fires only inside the window and a console that says why it held. In our replay of 1,147 real breathing traces, for each minute of beam inside the window, 56 seconds fell outside it with no prediction and 39 seconds with prediction, at the same beam time inside. That result rests on how far the tumour lags the chest, so we swept it: from 0 to 300 ms of lag the share outside falls from 48.3 % to 22.3 % with no prediction and from 35.2 % to 8.2 % with prediction at the same window. The worst case is 0 ms, the case we report. A gate that must close on time, every time, is a job for a real time base: the beam output closes by itself if the controller stops, so no software fault can leave the beam on. Check it: [design](DESIGN.md), [lag sweep](tests/target/lag-sweep-after.txt), [sources](docs/research/README.md).

**Innovation & AI Creativity.** The predictor is a straight line fit: it draws a line through the last 8 chest readings and extends it 480 ms ahead. The only thing learned is how many readings to use (8 to 32), picked on 166 training patients and tested on 251 others. We chose it because it has no hidden weights to check, it is a few lines of plain C, and it is easy to reason about when it is wrong. It only proposes. Plain code opens the beam only when the measured sample is fresh and in the window and the prediction agrees, so a wrong prediction can cost time but never puts the beam outside the window. On 1,147 held out traces from 251 patients, at the same beam time inside the window, beam time outside the window fell from 17,507 s to 12,097 s. A better model would change the result. In a host only compare, a linear model trained on the training patients (32 past readings) cut the median forecast error from 1.912 mm to 1.316 mm. With the same window it kept 18,248 s of beam time inside against 11,901 s for the straight line, so treatment would run about 53 % faster. On one trace (signal 2466) outside time fell from 73.32 s to 30.40 s at the same inside time. The gate is built so a model like that can be swapped in without touching the safety code. Check it: [prediction test](tests/target/t6-equal-after.txt), [predictor](src/predictor/README.md), [model compare](tools/predictor-compare-after.txt).

## In short

People with a lung tumour are treated while they breathe, so the tumour moves in and out of the beam. Exhale Gate tracks the breath, opens the beam only inside the planned window, and closes it by itself on any fault, on QNX 8.0. In a replay of 1,147 real breathing traces, it opened the beam on 802,543 in window steps and on 0 steps outside the window.

## Run it

Ubuntu 24.04 in WSL, the QNX SDP 8.0 kit for x86_64, and the QNX 8.0 quick start image for QEMU. Full steps: [BUILD.md](BUILD.md). The breathing data is fetched separately: [DATA.md](DATA.md). One command start after setup: `bash scripts/demo.sh` (one fresh QNX machine, the live console, Ctrl+C to stop).

```bash
source ~/qnx800/qnxsdp-env.sh
./scripts/build.sh
make test
# Breathing data: fetch once (613,515,264 bytes, MD5 checked), then the two exports the gate reads.
scripts/fetch-respdb.sh
python3 -m venv build/respdb-env
build/respdb-env/bin/pip install pandas==2.2.3
db=data/raw/open_access_rpm_signals_master.db
build/respdb-env/bin/python tools/respdb_tables.py export "$db" build/respdb-gate
build/respdb-env/bin/python tools/respdb_tables.py export "$db" build/respdb-all --all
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
| Console pages, and the console account refused on the beam | `src/console/t8-after.txt` |
| Permits close on time under load: 200 of 200, old build 100 of 200; fixed priorities from the start script; beam powers dropped | `src/beam/t9-after.txt` |
| Permit closes by itself, worded as our device's result | `evidence/permit-expiry.md` |
| A trained model against the straight line | `tools/predictor-compare-after.txt` |
| Gate 9 of 9, three runs in a row | `evidence/gate-3-runs.md` |

Try the permit pattern yourself in the [QNX codelab](codelab/markdown/permit-that-expires/permit-that-expires.md).

## Honest limits

- Research prototype, not a medical device. It has not run on a treatment machine or with a patient.
- It runs on QNX 8.0 in QEMU. The beam, the breathing sensor and the patient are simulated.
- The breathing traces are real recordings of a marker on the chest. The tumour follows them in a model with a set lag, not in measured tumour motion.
- The prediction cuts time outside the window, but it also cuts treatment speed. At the same window, inside time fell from 18,736 s to 9,849 s. The equal inside time result above widens the window by 0.50 mm on each edge to keep the inside time.
- The predictor runs at a lower priority than the controller. A late prediction is ignored, so the beam waits.

Source data: [RespDB record](https://www.fdr.uni-hamburg.de/record/17691) · [Licence: CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)

## Licence

Apache 2.0. See [LICENSE](LICENSE).
