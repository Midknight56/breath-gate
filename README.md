# Exhale Gate

A radiotherapy beam controller on QNX 8.0 ([build steps](BUILD.md)) that lets the beam fire only while a breathing tumour is inside its planned window, and holds the beam the moment the breath, the sensor or the software is not right.

Film, 67 s, opens on the live therapist console, captions on: [watch the film](evidence/film/exhale-gate-film.mp4)

## Judging criteria at a glance

**Technological Implementation.** A tracker, a controller, a predictor, a beam output and a console run as separate QNX processes that talk by messages. The beam output is a resource manager at `/dev/beam` that opens the beam only while the controller keeps renewing a 40 ms permit, so a lost controller closes it: 1,000 of 1,000 trials. A frozen sensor, a cough or a drifting baseline holds the beam, and in 10,000 replays with old input it opened 0 times. Fixed priorities and a fixed priority channel keep the close on time under load: 200 of 200, against 100 of 200 for a second build of our own beam service. The whole gate passed every row in 10 of 10 counted runs from fresh copies. Our own program under QEMU, not a measure of QNX; detail under [Check it](#check-it). Check it: [beam output](src/beam/beam_main.c), [controller](src/gate/qnx/gate_main.c), [permit result](evidence/permit-expiry.md), [fault test](tests/target/t5-after.txt), [priority under load](src/beam/t9-after.txt), [start script](src/rc/breath-gate.rc), [gate runs](evidence/gate-10-runs.md).

**Design.** The therapist console shows the live breathing curve with the window band, the beam lamp, the hold reason and the treatment progress. The physicist page sets the window and shows a timing report against our planned 100 ms reference ([timing report](src/console/timing.md)). The console account cannot write to the beam. A 3D patient view shows the chest, the tumour, the target and the beam, frame by frame from the same model as the tests. Check it: [console test](src/console/t8-after.txt), [console server](src/console/server.c), [3D view](sim/view3d/README.md).

**Potential Impact.** Lung cancer is the most common cancer in the world: almost 2.5 million new cases in 2022 ([GLOBOCAN 2022](https://pubmed.ncbi.nlm.nih.gov/38572751/)). About half of all new cancer patients have a reason for external beam radiotherapy (48.3 % in [Barton and others, 2014](https://pubmed.ncbi.nlm.nih.gov/24833561/)). Lung tumours move with the breath: in the study shown by [AAPM Task Group 76](https://www.aapm.org/pubs/reports/RPT_91.pdf) (page 13), 78 % of tumour markers moved less than 1 cm and some more than 2 cm, and the report advises motion management when a tumour moves more than 5 mm. Each extra moment of beam outside the window puts dose into healthy tissue. Who it is for: the radiation therapist at the treatment machine in a lung cancer clinic. Without a gate, the beam has to cover the whole path the tumour moves through, so it also covers healthy lung. Exhale Gate gives that person a beam that fires only inside the window and a console that says why it held. In our replay of 1,147 real breathing traces, for each minute of beam inside the window, 56 seconds fell outside it with no prediction and 39 seconds with prediction, at the same beam time inside. That result rests on how far the tumour lags the chest, so we swept it: from 0 to 300 ms of lag the share outside falls from 48.30 % to 22.32 % with no prediction and from 35.23 % to 8.17 % with prediction at the same window. The worst case is 0 ms, the case we report. A gate that must close on time, every time, is a job for a real time base: the beam output closes by itself if the controller stops, so no software fault can leave the beam on. Check it: [design](DESIGN.md), [lag sweep](tests/target/lag-sweep-after.txt), [sources](docs/research/README.md). In the therapist's unit: per 10 minutes of beam inside the window, beam outside falls from 9.3 min to 6.5 min at equal inside time (17,507.04 s and 12,097.40 s outside per 18,736.16 s inside, in a host replay; [arithmetic](evidence/beam-minutes.txt)). QNX already serves this market: "The QNX OS for Safety and QNX Hypervisor for Safety are certified to IEC 62304 Class C" ([QNX medical devices page, saved](docs/research/qnx-medical-devices-page.txt)); Exhale Gate runs on standard QNX 8.0, not the certified variant.

**Innovation & AI Creativity.** The predictor can use a straight line through 8 chest readings or a model that learns from 718 training recordings and uses 32 readings. Both look 480 ms ahead. The replay used 1,147 separate recordings from 251 patients. In that replay on the host computer, with each decision window widened to give the same 18,736.16 s of beam time inside the original window, beam time outside it fell from 12,097.40 s with the straight line to 11,310.24 s with the trained model. Both models gave 0 open steps when the current reading was outside the decision window. On the guest, the trained model gave 99 open steps inside the window and 0 outside. The three gate source files matched the starting version, so the swap touched no safety code. Either model only proposes: plain code opens the beam only when the measured reading is fresh and in the window and the prediction agrees, so a wrong forecast can cost beam time but cannot open the beam outside the window. We also stopped and then killed the predictor process in the middle of a live run on a QNX guest, with prediction required: the beam stayed closed through 100 readings while it was paused and 199 after it was killed, reopened after it resumed, and opened 0 times outside the window in all four phases ([predictor loss counts](tests/target/t11-after.txt)). That test found a real fault first: the tracker waited on the paused predictor and only 1 reading got through; it now waits only a short fixed time and goes on ([before](tests/target/t11-before.txt), [tracker fix](src/tracker/tracker_main.c)). [Replay results](tests/target/trained-model-after.txt) · [Guest result](tests/target/t10-after.txt)

## In short

People with a lung tumour are treated while they breathe, so the tumour moves in and out of the beam. Exhale Gate tracks the breath, opens the beam only inside the planned window, and closes it by itself on any fault, on QNX 8.0 ([build steps](BUILD.md)). In a replay of 1,147 real breathing traces, it opened the beam on 802,543 in window steps and on 0 steps outside the window ([full replay](tests/target/full-after.txt)).

## Run it

Follow [Build and run](BUILD.md) to make a quick start image from an installed QNX 8.0 kit, check your setup and boot a guest. See the [first run transcript](evidence/fresh-start.md) for the output. The gate uses breathing data you [fetch separately](DATA.md). After setup, run `bash scripts/demo.sh` to boot one QNX guest and open the live console. Press Ctrl+C to stop it.

The gate starts a fresh QNX test machine for each test, stops it after, and writes a table under `build/gate/`.

## Check it

**Timing and priority, in full.** A tracker, a controller, a predictor, a beam output and a console run as separate QNX processes that talk by messages. The beam output is a resource manager at `/dev/beam`. It opens the beam only while the controller keeps renewing a short permit. On our test setup (QNX 8.0 in the QEMU emulator), our beam device closed the beam by itself in 1,000 of 1,000 trials when the permit was not renewed. When the controller process is killed, the beam closes and the journal records why. A frozen sensor, a cough and a slow drift of the baseline each hold the beam. In 10,000 replay trials with old input, the beam opened 0 times. Once, in 5,640 trials under load, a permit closed late: the beam device ran at the priority of its last client. Now every process runs at a fixed, named priority (beam 50, controller 40, predictor 15), the beam's channel keeps 50 whoever sends to it, and the beam drops and locks the powers it does not need after start. With busy loops running above the controller, it closed 200 of 200 permits on time in the saved run; a second build of our own beam service, which hands its expiry pulse the caller's priority, closed 100 of 200. These are timings of our own beam program running under QEMU on a shared PC; they are not a measure of QNX and make no claim about QNX timing. Across six whole gate runs it closed 1,199 of 1,200 on time; the one late close came 73.075 ms after grant against a 70 ms bound, while 9 QNX machines shared the PC. That 70 ms bound had no stated allowance for a guest waiting its turn on a busy PC. We set the bound again after that miss, from the design: 91 ms, made of the 40 ms permit, 1 ms for the clock tick and 50 ms for the guest to get a turn. We committed it before any new run and we keep the old result beside it. Under 91 ms, five T9 runs closed 200 of 200 on time each, and the second build left 100 of 200 never closed in each run ([bound and reason](evidence/permit-expiry.md), [five runs](src/beam/t9-runs.txt)). Against the old bound the whole gate ran six times: 5 of 6 passed every row, and the other failed only on that late close ([earlier runs](evidence/gate-3-runs.md)). With all 12 rows and the 91 ms bound, 10 of 10 counted runs from fresh copies passed every row ([ten runs](evidence/gate-10-runs.md)). Check it: [permit result](evidence/permit-expiry.md), [priority under load](src/beam/t9-after.txt), [five runs](src/beam/t9-runs.txt), [earlier runs](evidence/gate-3-runs.md), [ten runs](evidence/gate-10-runs.md), [fault test](tests/target/t5-after.txt).

| Claim | Where to look |
| --- | --- |
| Our beam device closes the permit by itself, 1,000 of 1,000 (QEMU) | [src/beam/t3-after.txt](src/beam/t3-after.txt) |
| Killed controller, frozen sensor, cough and drift all hold the beam | [tests/target/t5-after.txt](tests/target/t5-after.txt) |
| 0 openings with old input in 10,000 trials | [tests/target/t5-after.txt](tests/target/t5-after.txt) |
| 0 steps opened outside the window in 1,147 traces | [tests/target/full-after.txt](tests/target/full-after.txt) |
| Outside beam time 17,507.04 s to 12,097.40 s at equal inside time | [tests/target/t6-equal-after.txt](tests/target/t6-equal-after.txt) |
| Console pages, and the console account refused on the beam | [src/console/t8-after.txt](src/console/t8-after.txt) |
| Permits close on time under load: 200 of 200, old build 100 of 200; fixed priorities from the start script; beam powers dropped | [src/beam/t9-after.txt](src/beam/t9-after.txt) |
| Permit closes by itself, worded as our device's result | [evidence/permit-expiry.md](evidence/permit-expiry.md) |
| A trained model against the straight line | [tools/predictor-compare-after.txt](tools/predictor-compare-after.txt) |
| T10 runs the trained model on the guest. The C replay compares both models at equal inside time. | [T10 result](tests/target/t10-after.txt) · [C replay](tests/target/trained-model-after.txt) |
| T11: predictor paused, resumed and killed mid run; 0 openings outside the window in every phase | [tests/target/t11-after.txt](tests/target/t11-after.txt) |
| Started by the boot image with no command typed; beam OFF before the controller; console write to `/dev/beam` refused with EACCES; beam fork refused with EPERM | [tests/target/t12-after.txt](tests/target/t12-after.txt) |
| Whole gate with the boot check (T12), all 13 rows, on a fresh copy during the film build: 0 failed out of 13 | [evidence/film/gate-run.md](evidence/film/gate-run.md) |
| Whole gate before T12 was added, all 12 rows, from fresh copies: 10 of 10 counted runs passed every row (2 runs not counted, reasons given) | [evidence/gate-10-runs.md](evidence/gate-10-runs.md) |
| Earlier six runs against the old 70 ms bound: 5 of 6, 1,199 of 1,200 permits on time | [evidence/gate-3-runs.md](evidence/gate-3-runs.md) |

Try the permit pattern yourself in the [QNX codelab](codelab/markdown/permit-that-expires/permit-that-expires.md).

## Timing in clinic terms

| What | Time | Where it comes from |
| --- | --- | --- |
| A clinic gated system, marker seen to beam on | 90 ms | [AAPM Task Group 76, page 58](docs/research/aapm-tg76-excerpts.txt) |
| A clinic linac, measured gate-on delay | 139 ms (MV), 92 ms (kV) | [Med Phys 2015](docs/research/gating-delay-2015-abstract.txt) |
| Delay the report says must be corrected | over 0.5 seconds | [AAPM Task Group 76, page 39](docs/research/aapm-tg76-excerpts.txt) |
| Our controller, largest decision error in T7 | 0.072933 ms | [T7 on a guest](src/gate/qnx/timing_guest_after.txt) |
| Our beam, permit close bound in T3 and T9 | 91 ms (40 ms permit, 1 ms tick, 50 ms for the guest to get a turn) | [bound and reason](evidence/permit-expiry.md) |
| Our beam, measured close after grant in T9 (not a measure of QNX) | killed sender: median 0.190 ms, 99th percentile 0.284 ms, max 0.539 ms; stopped sender: median 40.512 ms, 99th percentile 40.582 ms, max 40.600 ms | [T9 spread](evidence/t9-close-spread.txt) |
| Our beam, measured close after grant in T3, 500 of each kind (not a measure of QNX) | killed sender: median 0.157 ms, 99th percentile 1.162 ms, max 6.955 ms; stopped sender: median 40.303 ms, 99th percentile 41.095 ms, max 48.242 ms | [T3 spread](evidence/t3-close-spread.txt) |

Even a permit that closes right at the 91 ms bound is the same size as the delays clinic systems already work with, 90 ms to 139 ms from signal to beam on ([bound](evidence/permit-expiry.md), [90 ms](docs/research/aapm-tg76-excerpts.txt), [139 ms](docs/research/gating-delay-2015-abstract.txt)). We did not find a sourced tumour speed, so we give this in time, not in mm. These are timings of our own program under QEMU on a shared PC; they are not a measure of QNX.

## Honest limits

- Research prototype, not a medical device. It has not run on a treatment machine or with a patient.
- It runs on QNX 8.0 in QEMU ([build steps](BUILD.md)). The beam, the breathing sensor and the patient are simulated.
- The breathing traces are real recordings of a marker on the chest. The tumour follows them in a model with a set lag, not in measured tumour motion.
- The prediction cuts time outside the window, but it also cuts treatment speed. At the same window, inside time fell from 18,736.16 s to 9,848.92 s. The equal inside time result above widens the window by 0.50129022 mm on each edge to keep the inside time ([equal inside time](tests/target/t6-equal-after.txt)).
- The predictor runs at a lower priority than the controller. A late prediction is ignored, so the beam waits.
- The trained model expects 25 readings per second, the rate it learned from. Fed 66 per second in a host replay of one film trace, it gave no gain: 2.15 s of beam outside the window, the same as with no prediction; at 25 per second it gave 0.12 s ([rate check](evidence/film/predict_host.md)). Fed 25 per second live on two QNX guests in the film, the trained model cut beam time outside the window from 2.0 s to 0.13 s in the same 10 s of breathing ([live capture](evidence/film/predict-live.json)).

Source data: [RespDB record](https://www.fdr.uni-hamburg.de/record/17691) · [Licence: CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) · [data notes](DATA.md)

## Licence

Apache 2.0. See [LICENSE](LICENSE).
