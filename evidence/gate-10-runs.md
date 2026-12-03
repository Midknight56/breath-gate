# Whole gate, ten counted runs

Each run is a fresh clone of main at the same commit, a clean build, then all 12 rows on fresh QNX machines, while other lanes' QNX machines ran on the same PC. T9's bound is 91 ms ([why](permit-expiry.md)).
These are timings of our own program under QEMU on a shared PC; they are not a measure of QNX.

```bash
bash scripts/build.sh && bash scripts/gate.sh <fixed export> <full export>
```

**10 of 10 counted runs passed every row.**

| Run | Started | QNX machines up | Rows passed | T9 permits closed within 91 ms |
| --- | --- | --- | --- | --- |
| 1 | 03 Dec 2026 04:24 AM | 8 | stopped from outside after 154 s (exit 143), not counted | ended after T3 began ([run 1 log](gate-logs/run1.log)) |
| 2 | 03 Dec 2026 04:27 AM | 7 | 12 of 12 | shipped 200 of 200; second build 100 of 200, 100 never closed |
| 3 | 03 Dec 2026 04:44 AM | 11 | 12 of 12 | shipped 200 of 200; second build 100 of 200, 100 never closed |
| 4 | 03 Dec 2026 04:58 AM | 9 | 12 of 12 | shipped 200 of 200; second build 100 of 200, 100 never closed |
| 5 | 03 Dec 2026 05:12 AM | 9 | 12 of 12 | shipped 200 of 200; second build 100 of 200, 100 never closed |
| 6 | 03 Dec 2026 04:26 AM | 6 | 12 of 12 | shipped 200 of 200; second build 100 of 200, 100 never closed |
| 7 | 03 Dec 2026 04:45 AM | 9 | 12 of 12 | shipped 200 of 200; second build 100 of 200, 100 never closed |
| 8 | 03 Dec 2026 05:00 AM | 11 | 12 of 12 | shipped 200 of 200; second build 100 of 200, 100 never closed |
| 9 | 03 Dec 2026 05:13 AM | 8 | 12 of 12 | shipped 200 of 200; second build 100 of 200, 100 never closed |
| 10 | 03 Dec 2026 05:25 AM | 10 | a row could not start its machine: the PC limit of 14 QNX machines was reached by all lanes together, not counted | T5 log: "qvm: limit reached: 14 machines are up (max 14)" ([run 10 T5 log](gate-logs/run10-T5.log)) |
| 11 | 03 Dec 2026 05:22 AM | 7 | 12 of 12 | shipped 200 of 200; second build 100 of 200, 100 never closed |
| 12 | 03 Dec 2026 05:47 AM | 10 | 12 of 12 | shipped 200 of 200; second build 100 of 200, 100 never closed |

Run 1 was stopped from outside the gate (exit 143 is a stop signal), at about the time another lane on this PC stopped processes by name. We ran one more in its place.

Run 10 had one row (T5) that never started: the shared machine tool answered "limit reached: 14 machines are up (max 14)". Our code was not run, so it is neither a pass nor a fail. We ran one more in its place.

## Run 2

Commit ec147608ad98dcdfb6f472d1856bf3e3956e6fae. Started 03 Dec 2026 04:27 AM, 7 QNX machines up on the PC. Gate time 1010 s.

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

0 failed and 0 skipped out of 12 rows.

## Run 3

Commit ec147608ad98dcdfb6f472d1856bf3e3956e6fae. Started 03 Dec 2026 04:44 AM, 11 QNX machines up on the PC. Gate time 833 s.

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

0 failed and 0 skipped out of 12 rows.

## Run 4

Commit ec147608ad98dcdfb6f472d1856bf3e3956e6fae. Started 03 Dec 2026 04:58 AM, 9 QNX machines up on the PC. Gate time 780 s.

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

0 failed and 0 skipped out of 12 rows.

## Run 5

Commit ec147608ad98dcdfb6f472d1856bf3e3956e6fae. Started 03 Dec 2026 05:12 AM, 9 QNX machines up on the PC. Gate time 772 s.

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

0 failed and 0 skipped out of 12 rows.

## Run 6

Commit ec147608ad98dcdfb6f472d1856bf3e3956e6fae. Started 03 Dec 2026 04:26 AM, 6 QNX machines up on the PC. Gate time 1102 s.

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

0 failed and 0 skipped out of 12 rows.

## Run 7

Commit ec147608ad98dcdfb6f472d1856bf3e3956e6fae. Started 03 Dec 2026 04:45 AM, 9 QNX machines up on the PC. Gate time 865 s.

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

0 failed and 0 skipped out of 12 rows.

## Run 8

Commit ec147608ad98dcdfb6f472d1856bf3e3956e6fae. Started 03 Dec 2026 05:00 AM, 11 QNX machines up on the PC. Gate time 765 s.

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

0 failed and 0 skipped out of 12 rows.

## Run 9

Commit ec147608ad98dcdfb6f472d1856bf3e3956e6fae. Started 03 Dec 2026 05:13 AM, 8 QNX machines up on the PC. Gate time 753 s.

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

0 failed and 0 skipped out of 12 rows.

## Run 10 (not counted)

Commit ec147608ad98dcdfb6f472d1856bf3e3956e6fae. Started 03 Dec 2026 05:25 AM.

| Test | Check | Result | Log |
| --- | --- | --- | --- |
| S0 | One reading and an expiring permit | PASS |
| T1 | Window edges and interlocks | PASS |
| T2 | Patient dose inside and outside | PASS |
| T3 | Permit close and expiry | PASS |
| T4 | Fixed set of 200 traces | PASS |
| T5 | Fault holds and journal | FAIL (1) |
| T6 | Prediction and equal inside time | PASS |
| T7 | Controller timing report on the host and guest | PASS |
| T8 | Console pages in a hidden browser | PASS |
| T9 | Priority under load, dropped abilities and rc start | PASS |
| T10 | Trained predictor on a guest with unchanged gate code | PASS |
| T11 | Beam holds through predictor pause and loss | PASS |

## Run 11

Commit ec147608ad98dcdfb6f472d1856bf3e3956e6fae. Started 03 Dec 2026 05:22 AM, 7 QNX machines up on the PC. Gate time 1091 s.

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

0 failed and 0 skipped out of 12 rows.

## Run 12

Commit ec147608ad98dcdfb6f472d1856bf3e3956e6fae. Started 03 Dec 2026 05:47 AM, 10 QNX machines up on the PC. Gate time 768 s.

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

0 failed and 0 skipped out of 12 rows.
