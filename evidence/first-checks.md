# First checks: Breath Gate

Lane lead summary. Details: one file per check in `first-checks/`.

| # | Check | Result | Number | Plan change |
| --- | --- | --- | --- | --- |
| C1 | RespDB plays at real rate into a QNX process | PARTIAL: data and player done; guest run waits for a machine slot | md5 matched; 2,315 samples (66 per s) and 1,345 samples (25 per s) exported in mm | none yet |
| C2 | Permit that expires when the sender dies | PASS | OFF within 30 ms of the last permit, 1,000 of 1,000 | Bound = 20 ms permit + one 10 ms timer period |
| C3 | Headless patient model in lock step | PASS | Two runs, seed 123: 1,241 in / 91 out, all 3,960 state hashes equal | none |
| C4 | Plain linear predictor, 500 ms ahead | PASS | Pooled RMSE 2.129 mm (no prediction) to 1.786 mm; 8 of 10 test traces better | Prediction stays in the entry |
| C5 | Benchmark paper (DOI 10.1002/mp.17038) | PASS | Horizons, patient split, rate and error score read (C5 table numbers are a lead, see C5.md) | State our test in the paper's terms |
