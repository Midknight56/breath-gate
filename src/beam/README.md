# Beam permit check

Run T3 from the project root in Ubuntu with the QNX kit and named test machine runner.

```bash
bash src/beam/t3.sh breath-gate-g2-1
```

Add `--with-s0` after the machine name to run the original one sample check on the same machine.

The beam starts a timer when it accepts a permit. The timer sends a pulse, a short internal message, when the permit expires. The beam also turns OFF when the current permit holder closes its last handle. The read only status command returns the time the beam switched OFF.

Both paths append one row to the beam journal and flush it at once. Set `BG_BEAM_JOURNAL` to choose the file. The default is `beam-journal.csv`. Each row gives the monotonic time in nanoseconds, beam state 0, and reason `BG_HOLD_PROCESS_LOST` (7). Expiry uses the same reason because the beam can only tell that no fresh permit arrived. A controller can record a more specific reason in its own journal.

T3 checks that the simulated output starts OFF. It grants a permit and checks that a zero lifetime closes it at once. It rejects a short request, a lifetime above the cap, a hold reason on a positive permit and an unknown reason. An account with read access can see the output and cannot grant a permit.

T3 checks that closing a former holder or one copy of the active handle leaves the current permit on. Closing its last copy turns it off and records one row. T3 also uses a new sender for each trial. An independent reader first sees the grant. The test then kills 500 senders and stops 500 senders. The stopped senders keep their device open until after the check. No reader contacts the beam between the loss and the bound.

Every trial needs a recorded transition to OFF within 70 ms of the grant. Each permit lasts 40 ms. For stopped senders, T3 checks that the recorded transition follows expiry. T3 verifies one journal row per transition and reads OFF from the public device. This bound applies to the trial runs.
