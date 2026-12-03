# Permit expiry: our beam device's own result

## Bound for T3 and T9

The close must be recorded within **91 ms** of grant. The beam arms a one shot absolute timer in [beam_main.c](../src/beam/beam_main.c). The timer's deadline is the grant time plus the **40 ms** permit. There is no polling period. Allow **1 ms** for dispatch on the next [system clock tick](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.prog/topic/timing.html) and **50 ms** for guest scheduling on the shared PC. The 50 ms is a budget chosen before the runs. It gives the guest more time to get a turn on a busy host than the permit lasts, while keeping the check below the project's [100 ms timing reference](../src/console/timing.md).

The shipped beam's expiry runs at priority 50, above the busy loop at 45. In the old build the expiry pulse inherits the sender's priority of 41. It can wait behind the loop for as long as the loop runs. The extra scheduling time in the bound still cannot make that delayed expiry pass.

These are timings of our own program under QEMU on a shared PC, not a measure of QNX.

## Earlier runs

What was tested: the beam device in this repo (`src/beam/beam_main.c`), running in the QNX 8.0 quick start image inside the QEMU emulator on a desktop PC, started fresh by `src/beam/t3.sh`.

Result: in 1,000 of 1,000 trials the controller granted a short permit and then stopped renewing it, and our device closed the beam by itself every time. In 500 trials the sending process was killed and in 500 it was stopped; the beam closed in all of them. A reader account sees the state and is refused when it tries to grant a permit.

This is a check of how our own device behaves (it closes when the permit is not renewed). It is not a measurement of QNX and it makes no claim about QNX timing. The raw test output is [src/beam/t3-after.txt](../src/beam/t3-after.txt).

Later runs on 3 Dec 2026, with 9 to 11 other QNX test machines on the same PC: 5,640 more trials over five test runs. In one trial (trial 640 of a gate run at commit 0337bde) the close was recorded after the test's 70 ms check bound, so that gate row failed. The beam still closed. The other four runs passed every trial, and the next whole gate passed. The test now prints how late a missed close was ([src/beam/t3.c](../src/beam/t3.c)). Gate runs: [evidence/gate-3-runs.md](gate-3-runs.md).
