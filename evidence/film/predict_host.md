# Live prediction host replay

The live setup gave the trained model 66 readings per second. Its weights
require 25. The 32 readings then spanned about 470 ms instead of 1,240 ms.
The film still scored the beam 480 ms ahead. The trained setting now feeds
the same 25 reading per second trace to both arms. The baseline setting
keeps the original 66 reading per second trace.

## Measured result

The host replay used recording 866, the film window of ±3 mm, and the same
ten seconds of breathing in each arm. It used the tracker timestamps,
model loader, forecast and gate decisions. Each settled decision counted
for one sample interval. The beam position was scored 480 ms later,
rounded to the nearest reading as in the film.

| Readings per second | Model | Inside | Outside | Clip duty |
| --- | --- | --- | --- | --- |
| 66 | Off | 4.62 s | 2.15 s | 67.73% |
| 66 | Straight line | 1.47 s | 0.11 s | 15.76% |
| 66 | Trained | 4.45 s | 2.15 s | 66.06% |
| 25 | Off | 4.68 s | 2.08 s | 67.60% |
| 25 | Straight line | 1.80 s | 0.16 s | 19.60% |
| 25 | Trained | 1.72 s | 0.12 s | 18.40% |

The two model files loaded with eight and 32 readings, respectively, and
both reported a 480 ms delay. The trained forecasts matched the reference
calculation in oldest first order at both rates. Shifting and scaling the
trace changed both forecasts in the same units. Repeating the previous
forecast never opened the gate for a new reading. The host checks passed.

The film reads the same console duty field for both arms. The console divides
beam time by time since that controller started. The film starts the two
controllers in sequence. As a control, scoring the 66 rate trace from its
first reading gave 54.74% off and 49.95% trained. Adding 15 seconds of idle
time to the off arm alone changed its duty to 26.94% with the same openings.
This shows why console duty can rank the arms differently. The original
guest timing was outside this host replay.

## Reruns

T10 scores the current reading. The host replay of its 25 reading per
second trace matched 99 inside and zero outside on that measure. The same
openings score 61 inside and 38 outside at 480 ms ahead. The trained model
report already compares delayed beam time at 25 readings per second, with
inside time matched. Both receipts and the root README numbers still apply.
The film needs a fresh live capture for a trained model receipt at 25
readings per second. No guests ran for this check.
