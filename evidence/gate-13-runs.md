# Whole gate, five counted runs of all 13 rows

Each run is a fresh clone of main at the same commit, a clean build, then all 13 rows on fresh QNX machines, each gate alone inside the shared timing lock, while other lanes' QNX machines ran on the same PC. T9's bound is 91 ms ([why](permit-expiry.md)). Run count and pass rule were committed before the first run ([plan](gate-13-plan.md)). The older 12 row record is kept as history ([ten runs](gate-10-runs.md)). Each run's row logs are saved: [run 1](gate-logs/13-run1/report.md), [run 2](gate-logs/13-run2/report.md), [run 3](gate-logs/13-run3/report.md), [run 4](gate-logs/13-run4/report.md), [run 5](gate-logs/13-run5/report.md).
These are timings of our own program under QEMU on a shared PC; they are not a measure of QNX.

```bash
bash scripts/build.sh && bash scripts/gate.sh <fixed export> <full export>
```

**5 of 5 counted runs passed every row.**

| Run | Commit and start | QNX machines up | Rows passed | T9 permits closed within 91 ms |
| --- | --- | --- | --- | --- |
| 1 | 8ec8940, 03 Dec 2026 12:29 PM | 4 | 13 of 13 | shipped 200 of 200; second build 100 of 200, 100 never closed |
| 2 | 8ec8940, 03 Dec 2026 01:16 PM | 3 | 13 of 13 | shipped 200 of 200; second build 100 of 200, 100 never closed |
| 3 | 8ec8940, 03 Dec 2026 02:08 PM | 1 | 13 of 13 | shipped 200 of 200; second build 100 of 200, 100 never closed |
| 4 | 8ec8940, 03 Dec 2026 02:58 PM | 1 | 13 of 13 | shipped 200 of 200; second build 100 of 200, 100 never closed |
| 5 | 8ec8940, 03 Dec 2026 03:31 PM | 2 | 13 of 13 | shipped 200 of 200; second build 100 of 200, 100 never closed |

## Run 1

Commit 8ec894056d05b12f076baecc560088ab12f147fa. Started 03 Dec 2026 12:29 PM, 4 QNX machines up on the PC. Gate time 814 s.

| Test | Check | Result |
| --- | --- | --- |
| S0 | One reading and an expiring permit | PASS |
| T1 | Window edges and interlocks | PASS |
| T2 | Patient dose inside and outside | PASS |
| T3 | Permit close and expiry | PASS |
| T4 | Fixed set of 200 traces | PASS |
| T5 | Fault holds and journal | PASS |
| T6 | Prediction and equal inside time | PASS |
| T7 | Controller timing report on the host and guest | PASS |
| T8 | Console pages in a hidden browser | PASS |
| T9 | Priority under load, dropped abilities and rc start | PASS |
| T10 | Trained predictor on a guest with unchanged gate code | PASS |
| T11 | Beam holds through predictor pause and loss | PASS |
| T12 | Stack startup and permission policy | PASS |

0 failed and 0 skipped out of 13 rows.

## Run 2

Commit 8ec894056d05b12f076baecc560088ab12f147fa. Started 03 Dec 2026 01:16 PM, 3 QNX machines up on the PC. Gate time 766 s.

| Test | Check | Result |
| --- | --- | --- |
| S0 | One reading and an expiring permit | PASS |
| T1 | Window edges and interlocks | PASS |
| T2 | Patient dose inside and outside | PASS |
| T3 | Permit close and expiry | PASS |
| T4 | Fixed set of 200 traces | PASS |
| T5 | Fault holds and journal | PASS |
| T6 | Prediction and equal inside time | PASS |
| T7 | Controller timing report on the host and guest | PASS |
| T8 | Console pages in a hidden browser | PASS |
| T9 | Priority under load, dropped abilities and rc start | PASS |
| T10 | Trained predictor on a guest with unchanged gate code | PASS |
| T11 | Beam holds through predictor pause and loss | PASS |
| T12 | Stack startup and permission policy | PASS |

0 failed and 0 skipped out of 13 rows.

## Run 3

Commit 8ec894056d05b12f076baecc560088ab12f147fa. Started 03 Dec 2026 02:08 PM, 1 QNX machines up on the PC. Gate time 772 s.

| Test | Check | Result |
| --- | --- | --- |
| S0 | One reading and an expiring permit | PASS |
| T1 | Window edges and interlocks | PASS |
| T2 | Patient dose inside and outside | PASS |
| T3 | Permit close and expiry | PASS |
| T4 | Fixed set of 200 traces | PASS |
| T5 | Fault holds and journal | PASS |
| T6 | Prediction and equal inside time | PASS |
| T7 | Controller timing report on the host and guest | PASS |
| T8 | Console pages in a hidden browser | PASS |
| T9 | Priority under load, dropped abilities and rc start | PASS |
| T10 | Trained predictor on a guest with unchanged gate code | PASS |
| T11 | Beam holds through predictor pause and loss | PASS |
| T12 | Stack startup and permission policy | PASS |

0 failed and 0 skipped out of 13 rows.

## Run 4

Commit 8ec894056d05b12f076baecc560088ab12f147fa. Started 03 Dec 2026 02:58 PM, 1 QNX machines up on the PC. Gate time 763 s.

| Test | Check | Result |
| --- | --- | --- |
| S0 | One reading and an expiring permit | PASS |
| T1 | Window edges and interlocks | PASS |
| T2 | Patient dose inside and outside | PASS |
| T3 | Permit close and expiry | PASS |
| T4 | Fixed set of 200 traces | PASS |
| T5 | Fault holds and journal | PASS |
| T6 | Prediction and equal inside time | PASS |
| T7 | Controller timing report on the host and guest | PASS |
| T8 | Console pages in a hidden browser | PASS |
| T9 | Priority under load, dropped abilities and rc start | PASS |
| T10 | Trained predictor on a guest with unchanged gate code | PASS |
| T11 | Beam holds through predictor pause and loss | PASS |
| T12 | Stack startup and permission policy | PASS |

0 failed and 0 skipped out of 13 rows.

## Run 5

Commit 8ec894056d05b12f076baecc560088ab12f147fa. Started 03 Dec 2026 03:31 PM, 2 QNX machines up on the PC. Gate time 755 s.

| Test | Check | Result |
| --- | --- | --- |
| S0 | One reading and an expiring permit | PASS |
| T1 | Window edges and interlocks | PASS |
| T2 | Patient dose inside and outside | PASS |
| T3 | Permit close and expiry | PASS |
| T4 | Fixed set of 200 traces | PASS |
| T5 | Fault holds and journal | PASS |
| T6 | Prediction and equal inside time | PASS |
| T7 | Controller timing report on the host and guest | PASS |
| T8 | Console pages in a hidden browser | PASS |
| T9 | Priority under load, dropped abilities and rc start | PASS |
| T10 | Trained predictor on a guest with unchanged gate code | PASS |
| T11 | Beam holds through predictor pause and loss | PASS |
| T12 | Stack startup and permission policy | PASS |

0 failed and 0 skipped out of 13 rows.
