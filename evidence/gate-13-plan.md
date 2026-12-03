# Whole gate, five runs of all 13 rows: plan

Written and committed before the first run. The record goes in [gate-13-runs.md](gate-13-runs.md).

- Commit under test: the commit that adds this file. Every run clones it fresh and builds it clean.
- Run count: 5 counted runs.
- Pass rule: a counted run passes when all 13 rows pass (0 failed and 0 skipped). The set passes when 5 of 5 counted runs pass.
- Not counted, and replaced by a new run: a run stopped from outside the gate, or a row that could not start its QNX machine because the PC limit of QNX machines was reached. The record keeps every run, counted or not, with its log.
- T9 bound stays 91 ms ([why](permit-expiry.md)). No bound changes after a result.
- Each run's gate step runs alone inside the shared timing lock. Clone and build run outside it.
- These are timings of our own program under QEMU on a shared PC; they are not a measure of QNX.
