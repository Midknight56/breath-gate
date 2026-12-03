# Exhale Gate checks

| Test | Check | Result | Log |
| --- | --- | --- | --- |
| S0 | One reading and an expiring permit | PASS | [S0.log](S0.log) |
| T1 | Window edges and interlocks | PASS | [T1.log](T1.log) |
| T2 | Patient dose inside and outside | PASS | [T2.log](T2.log) |
| T3 | Permit close and expiry | PASS | [T3.log](T3.log) |
| T4 | Fixed set of 200 traces | PASS | [T4.log](T4.log) |
| T5 | Fault holds and journal | PASS | [T5.log](T5.log) |
| T6 | Prediction and equal inside time | PASS | [T6.log](T6.log) |
| T7 | Controller timing report on the host and guest | PASS | [T7.log](T7.log) |
| T8 | Console pages in a hidden browser | PASS | [T8.log](T8.log) |
| T9 | Priority under load, dropped abilities and rc start | PASS | [T9.log](T9.log) |
| T10 | Trained predictor on a guest with unchanged gate code | PASS | [T10.log](T10.log) |

0 failed and 0 skipped out of 11 rows.

- T4: traces/2264.txt, step 104, 25 samples per second, 60 seconds, 0/1500 open steps (0.00% duty), zero open outside the window
- T4: traces/259.txt, step 72, 66 samples per second, 60 seconds, 450/3960 open steps (11.36% duty), zero open outside the window
- T4: 200 real traces, 1267470 samples
- T4: fast amplitude: 87784/577596 in window steps open (15.20%), 0 open outside the window
- T4: fast phase: 12378/16281 in window steps open (76.03%), 0 open outside the window
- T4: fast required prediction: 8992/51744 in window steps open (17.38%), 0 open outside the window
- T4: The paced planning trace ranged from 141.894 to 152.910 mm. 0 of 1500 samples were inside the default window of minus 3 to plus 3 mm. The beam opened for 0 steps.

- T5 PASS: output closed after controller process loss
- T5 PASS: journal recorded the process loss reason
- T5 PASS: sensor freeze held with the stale sample reason
- T5 PASS: cough held while the sample was still in the window
- T5 PASS: baseline drift held while the sample was still in the window
- T5 PASS: 0 observed openings with old input in 10000 replay trials

- Forecast parity: 3,784,086 readings, max absolute difference 2.84217094304e-14 mm.
- T6: 1147 of 1147 test traces, 251 patients, 480 ms delay.
- T6: With the same window, prediction changed inside time from 18736.16 s to 9848.92 s and outside time from 17507.04 s to 5356.56 s.
- T6: With 0.50129022 mm added to each decision window edge, prediction held inside time at 18736.16 s and changed outside time from 17507.04 s to 12097.40 s.

- T7: signed milliseconds, inclusive 100 ms limit and invalid input checks passed
- Largest absolute error: 0.031597 ms
- T7: the console served a passing 100 ms report for both controller transitions

- T9: busy loops running at priorities 45 and 15
- T9: 200/200 permits closed within 70 ms of grant (40 ms lifetime)
- T9: 100 killed senders and 100 stopped senders each recorded one row
- T9: busy loops running at priorities 45 and 15
- T9 control: 100/200 permits closed within 70 ms of grant
- T9 rc: beam 50f
- T9 rc: gate-core 40f
- T9: beam abilities dropped and locked; fork refused
- T9 PASS: shipped beam closed every permit on time with a busy loop above the controller

- T10: Journal: 99 open steps inside, 0 outside. 229 of 500 readings outside. 469 predictions received, 99 permits granted.
- T10 PASS: trained model ran on the guest, 0 open steps outside the window, gate code unchanged (hash 7f06d1caf6c6)
