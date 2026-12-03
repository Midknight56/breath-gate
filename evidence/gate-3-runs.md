# Exhale Gate gate, three runs in a row

Each run is a fresh clone of main at f465721 and a clean build, on 2 Dec 2026, while other QNX test machines ran on the same PC (9 to 13 up). Command per run:

```bash
bash scripts/build.sh && bash scripts/gate.sh <fixed export> <full export>
```

## Run 1 (commit f465721)

| Row | Test | Result |
| --- | --- | --- |
| S0 | One sample and an expiring permit | PASS |
| T1 | Window edges and interlocks | PASS |
| T2 | Patient dose inside and outside | PASS |
| T3 | Permit close and expiry | PASS |
| T4 | Fixed set of 200 traces | PASS |
| T5 | Fault holds and journal | PASS |
| T6 | Prediction and equal inside time | PASS |
| T7 | Controller timing report on the host and guest | PASS |
| T8 | Console pages in a hidden browser | PASS |
0 failed and 0 skipped out of 9 rows.

## Run 2 (commit f465721)

| Row | Test | Result |
| --- | --- | --- |
| S0 | One sample and an expiring permit | PASS |
| T1 | Window edges and interlocks | PASS |
| T2 | Patient dose inside and outside | PASS |
| T3 | Permit close and expiry | PASS |
| T4 | Fixed set of 200 traces | PASS |
| T5 | Fault holds and journal | PASS |
| T6 | Prediction and equal inside time | PASS |
| T7 | Controller timing report on the host and guest | PASS |
| T8 | Console pages in a hidden browser | PASS |
0 failed and 0 skipped out of 9 rows.

## Run 3 (commit f465721)

| Row | Test | Result |
| --- | --- | --- |
| S0 | One sample and an expiring permit | PASS |
| T1 | Window edges and interlocks | PASS |
| T2 | Patient dose inside and outside | PASS |
| T3 | Permit close and expiry | PASS |
| T4 | Fixed set of 200 traces | PASS |
| T5 | Fault holds and journal | PASS |
| T6 | Prediction and equal inside time | PASS |
| T7 | Controller timing report on the host and guest | PASS |
| T8 | Console pages in a hidden browser | PASS |
0 failed and 0 skipped out of 9 rows.

## Run 4 on main at b2de44f (3 Dec 2026)

A fresh clone of main at b2de44f (after the judge round 1 fixes) and a clean build, while other QNX test machines ran on the same PC. Total time 484 s.

| Row | Test | Result |
| --- | --- | --- |
| S0 | One sample and an expiring permit | PASS |
| T1 | Window edges and interlocks | PASS |
| T2 | Patient dose inside and outside | PASS |
| T3 | Permit close and expiry | PASS |
| T4 | Fixed set of 200 traces | PASS |
| T5 | Fault holds and journal | PASS |
| T6 | Prediction and equal inside time | PASS |
| T7 | Controller timing report on the host and guest | PASS |
| T8 | Console pages in a hidden browser | PASS |

0 failed and 0 skipped out of 9 rows.

## Runs 5 and 6 (3 Dec 2026)

| Run | Commit | Rows passed | Note |
| --- | --- | ---: | --- |
| 5 | 0337bde | 8 of 9 | T3 FAIL: trial 640 of 1,000 recorded its close after the 70 ms check bound; 11 machines up on the PC. The beam closed. |
| 6 | 853f57e | 9 of 9 | Fresh clone and clean build, 490 s. T3 now prints how late a miss is. |

Between runs 5 and 6, three standalone T3 runs passed 3,000 of 3,000 trials. See [permit-expiry.md](permit-expiry.md).
