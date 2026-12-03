# Exhale Gate checks

Run from the project root in Ubuntu. Use the trace exports described in the [trace guide](../../tools/README.md). Set `BG_GATE_PYTHON` to a Python with NumPy installed outside the worktree. Set `BG_T8_PYTHON` as described in the [console guide](../../src/console/README.md).

```bash
BG_GATE_GUEST_PREFIX=breath-gate-g2 bash scripts/gate.sh build/respdb-gate build/respdb-all
bash scripts/gate.sh --full build/respdb-all
```

The first command runs S0 and T1 through T8. T4 keeps the fixed list of 200 traces. T7 checks the timing report with known inputs on the host and runs the timing trace on a named guest. The report and each test log go in a new folder under `build/gate`. Set `BG_GATE_OUTPUT` to choose another parent folder. A skipped or failed row gives the command a nonzero exit code.

If the machine pool is full, the next guest boot retries every 30 seconds for up to one hour.

The second command replays every held out trace at its recorded rate using the host gate logic. It checks that every opened step is in the amplitude window. It reports the trace and sample counts.

T5 checks the simulated output and its recorded reason after a sensor freeze, a cough, baseline drift and controller process loss. The old sample check repeats 10,000 times with the replay clock. The process loss check reads the beam journal. T3 checks the same record for closure and expiry.

T6 also widens each prediction decision window by the same number of millimetres on both sides. The patient model keeps its original window. The test chooses the widening on the held out traces so the simulated inside time matches the run without prediction. It reports the outside time at that match. This is a comparison on this set of traces.
