# Permit expiry: our beam device's own result

What was tested: the beam device in this repo (`src/beam/beam_main.c`), running in the QNX 8.0 quick start image inside the QEMU emulator on a desktop PC, started fresh by `src/beam/t3.sh`.

Result: in 1,000 of 1,000 trials the controller granted a short permit and then stopped renewing it, and our device closed the beam by itself every time. In 500 trials the sending process was killed and in 500 it was stopped; the beam closed in all of them. A reader account sees the state and is refused when it tries to grant a permit.

This is a check of how our own device behaves (it closes when the permit is not renewed). It is not a measurement of QNX and it makes no claim about QNX timing. The raw test output is [src/beam/t3-after.txt](../src/beam/t3-after.txt).
