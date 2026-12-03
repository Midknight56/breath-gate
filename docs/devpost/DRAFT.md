# Exhale Gate

Exhale Gate uses breathing readings to control a software beam on QNX. The beam waits for the planned window and turns off if its permit expires.
<!-- 145 characters -->

## Judging criteria at a glance

**Technological Implementation.** The beam device owns its permit and closes when the controller stops renewing it. On our QEMU test setup, our device closed the beam by itself in all 1,000 trials. [Check it](https://github.com/Midknight56/breath-gate/blob/main/evidence/permit-expiry.md)

**Design.** The therapist sees the live breathing curve for the last 25 seconds, the planned window, the beam lamp and the reason for a hold. The physicist page shows the active window, and the console account cannot grant a permit. [Check it](https://github.com/Midknight56/breath-gate/blob/main/src/console/README.md) · [Measured timing report](https://github.com/Midknight56/breath-gate/blob/main/tests/target/t7-live-after.txt)

**Potential Impact.** Lung cancer is the most common cancer in the world, and lung tumours move with the breath, so a beam aimed at a fixed spot also hits healthy lung. In our replay of real breathing traces, prediction cut the share of beam time outside the window from almost half to 39.2 %, at the same beam time inside. [Check it](https://github.com/Midknight56/breath-gate/blob/main/docs/research/README.md)

**Innovation & AI Creativity.** The predictor is a plain straight line fit through recent readings, and it can hold the beam but never grant a permit. We tested a trained linear model against it in a replay on the host computer: forecast error fell to 1.316 mm and much more beam time stayed inside at the same window, and the gate takes such a model with no change to the safety code. [Check it](https://github.com/Midknight56/breath-gate/blob/main/tools/predictor-compare-after.txt)

## In short

Film, 67 s, opens on the live therapist console, captions on: [watch the film](https://github.com/Midknight56/breath-gate/blob/main/evidence/film/exhale-gate-film.mp4) · [film notes](https://github.com/Midknight56/breath-gate/blob/main/film/README.md)

The project explores how a radiotherapy beam can wait for the right part of a breath. The gate checks the latest chest reading against the planned window and holds the software beam if the reading is old or irregular.

## What it does

The therapist console shows the breathing curve, the planned window, the beam state, progress and why the beam is held. The physicist can view the active window settings and open the controller report. The console account can read the beam state but cannot grant a permit. [Console guide](https://github.com/Midknight56/breath-gate/blob/main/src/console/README.md) [Console check](https://github.com/Midknight56/breath-gate/blob/main/src/console/t8-after.txt)

The film shows the chest, tumour, target and beam from the patient model. The fault check covers a cough, slow drift, a frozen sensor and loss of the controller process. [Patient view](https://github.com/Midknight56/breath-gate/blob/main/sim/view3d/README.md) [Fault check](https://github.com/Midknight56/breath-gate/blob/main/tests/target/t5-after.txt)

## How it was built

The tracker and controller exchange QNX messages. The tracker sends a chest reading and its capture time. The controller checks it before renewing the beam permit. [Tracker source](https://github.com/Midknight56/breath-gate/blob/main/src/tracker/tracker_main.c) [Controller source](https://github.com/Midknight56/breath-gate/blob/main/src/gate/qnx/gate_main.c)

A QNX resource manager handles requests to the beam device at `/dev/beam`. It keeps its own permit deadline and turns the output off when the permit expires. [Beam source](https://github.com/Midknight56/breath-gate/blob/main/src/beam/beam_main.c)

The predictor extends the recent trend in chest position. Training chooses how many recent readings to use from the [RespDB recordings](https://www.fdr.uni-hamburg.de/record/17691). The predictor sends a proposal at lower priority than the controller. The controller checks that the reading and proposal are current before it acts. [Predictor source](https://github.com/Midknight56/breath-gate/blob/main/src/predictor/predictor_main.c) [Training notes](https://github.com/Midknight56/breath-gate/blob/main/src/predictor/README.md) [Decision checks](https://github.com/Midknight56/breath-gate/blob/main/src/gate/core/gate_core.c)

Every process runs with a fixed SCHED_FIFO priority set by the start script: the beam service highest, then the controller and tracker, then the predictor and the console. The beam's channel keeps its own priority, so its expiry pulse is never handled at the priority of a slower client. We tested this against a second build of our own beam service that hands its pulse the caller's priority: with busy loops running, our shipped build closed 200 of 200 permits on time and the second build 100 of 200. At start the beam service drops and locks the powers it never needs (spawning, changing user, physical memory, interrupts and others) through procmgr_ability, so a fork from it is refused. These are timings of our own beam program running under QEMU on a shared PC; they are not a measure of QNX and make no claim about QNX timing. [Start script](https://github.com/Midknight56/breath-gate/blob/main/src/rc/breath-gate.rc) [Priority result](https://github.com/Midknight56/breath-gate/blob/main/src/beam/t9-after.txt)

The QNX image starts the stack by itself at boot through a startup hook built with mkqnximage. A fresh boot check reads that the beam is OFF before the controller starts, that the console account is refused write access to the beam device (EACCES), and that the beam process cannot fork (EPERM). [Start hook](https://github.com/Midknight56/breath-gate/blob/main/src/image/post_start.exhale) [Boot check](https://github.com/Midknight56/breath-gate/blob/main/tests/target/t12-after.txt)

The whole gate runs all 13 checks from a fresh copy on fresh QNX machines and saves each table. At commit 8ec8940, 5 of 5 counted runs from fresh copies passed all 13 rows, with the run count and pass rule committed before the first run. [Gate runs](https://github.com/Midknight56/breath-gate/blob/main/evidence/gate-13-runs.md) The film build ran all 13 and 0 failed. [Film gate](https://github.com/Midknight56/breath-gate/blob/main/evidence/film/gate-run.md) Before the boot check was added, 10 of 10 counted runs passed all 12 rows. [Gate runs](https://github.com/Midknight56/breath-gate/blob/main/evidence/gate-10-runs.md)

## Challenges

A frozen sensor can keep reporting a believable position. The controller checks the age of the reading. A cough or slow drift can trigger a hold even while the reading is still inside the window. The journal records the reason. [Fault check](https://github.com/Midknight56/breath-gate/blob/main/tests/target/t5-after.txt)

Exhale Gate is a research prototype, not a medical device. It ran on QNX in a QEMU virtual machine. The beam, sensor and patient were simulated. We used real chest marker recordings, and the patient model used the chest signal to estimate tumour motion with a set lag. There were no trials on a treatment machine or with a patient. [Project limits](https://github.com/Midknight56/breath-gate/blob/main/README.md#honest-limits)

## What we learned

The beam device can close on its own if the controller goes away. A late prediction is ignored, so the beam waits when a current prediction is required. [Permit check](https://github.com/Midknight56/breath-gate/blob/main/evidence/permit-expiry.md) [Decision checks](https://github.com/Midknight56/breath-gate/blob/main/src/gate/core/gate_core.c)

Keeping the original window cut beam time both inside and outside it. Widening the decision window at both edges restored the inside time in the replay while still reducing time outside the modelled window. [Prediction check](https://github.com/Midknight56/breath-gate/blob/main/tests/target/t6-equal-after.txt)

## What is next

We would check the permit with a bench output and replay traces with measured tumour motion. Those checks would help show where the chest signal is a poor guide to tumour position.

## Built with

- QNX
- QNX resource manager (`/dev/beam`)
- QNX message passing and pulses
- QNX fixed priority channels and SCHED_FIFO
- QNX procmgr_ability
- C
- QEMU
- HTML and JavaScript

## Codelab

A permit that expires: fail safe outputs with a QNX resource manager [`codelab/markdown/permit-that-expires/permit-that-expires.md`](https://github.com/Midknight56/breath-gate/blob/main/codelab/markdown/permit-that-expires/permit-that-expires.md)

## Video guide

- 0:00 The therapist console, live: the breath, the window and the beam.
- 0:12 The beam fires only while the tumour is in the window.
- 0:22 A cough, a frozen sensor or a lost process holds the beam.
- 0:34 Prediction cuts beam time outside the window.
- 0:44 A recorded gate run from a fresh copy.
- 0:59 Five counted runs at 8ec8940.
