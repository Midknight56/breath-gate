"""Check the gate journal and the four predictor phases against the replay."""

from bisect import bisect_right
import csv
from pathlib import Path
import sys

import numpy as np

from t10 import STEP_NS, prepare


PHASES = ("before", "stopped", "resumed", "killed")
STALE_READING = 1
PREDICTION_HOLD = 6


def check(work):
    values = np.loadtxt(work / "trace.txt")
    inside = (values >= -3) & (values <= 3)
    with (work / "phases.csv").open(newline="") as source:
        markers = [(row[0], *map(int, row[1:])) for row in csv.reader(source)]
    if tuple(row[0] for row in markers) != (*PHASES, "end"):
        raise ValueError("missing phase markers")
    _, times, samples, predictions, captures, outputs, reasons = zip(*markers)
    start = captures[-1] - (len(values) - 1) * STEP_NS
    if (times != tuple(sorted(set(times))) or not times[0] <= start < times[1]
            or samples[0] != 0 or samples[-1] != len(values)):
        raise ValueError("invalid replay bounds")

    with (work / "t11-journal.csv").open(newline="") as source:
        rows = [tuple(map(int, row)) for row in csv.reader(source)]
    last_time, last_on = start, 0
    holds = [[0, 0] for _ in PHASES]
    for time, on, reason in rows:
        if (not last_time <= time < times[-1] or on != 1 - last_on
                or (reason == 0) != bool(on)):
            raise ValueError("invalid journal transition")
        if on and time >= start + len(values) * STEP_NS:
            raise ValueError("opening after the replay")
        phase = bisect_right(times, time) - 1
        if reason in (PREDICTION_HOLD, STALE_READING):
            holds[phase][int(reason == STALE_READING)] += 1
        last_time, last_on = time, on
    if last_on:
        raise ValueError("missing final close")

    opened = [[0, 0] for _ in PHASES]
    opportunities = [0] * len(PHASES)
    index = active = 0
    for step, in_window in enumerate(inside):
        capture = start + step * STEP_NS
        phase = bisect_right(times, capture) - 1
        opportunities[phase] += int(in_window)
        opened_in_step = False
        while index < len(rows) and rows[index][0] < capture + STEP_NS:
            _, active, _ = rows[index]
            opened_in_step |= bool(active)
            index += 1
        if active or opened_in_step:
            opened[phase][int(not in_window)] += 1

    print("T11 | Phase | Readings | Inside readings | Predictions | Open inside | "
          "Open outside | Prediction holds | Stale reading holds")
    for i, phase in enumerate(PHASES):
        readings = samples[i + 1] - samples[i]
        forecasts = predictions[i + 1] - predictions[i]
        counts = (readings, opportunities[i], forecasts, *opened[i], *holds[i])
        print("T11 | " + " | ".join(map(str, (phase, *counts))))

    # Compare the snapshots to the replay clock. Allow a reading at the signal
    # boundary to arrive just before or just after its snapshot.
    stops = (1, 3)
    for i in range(1, len(times) - 1):
        expected = min(len(values), (times[i] - start) // STEP_NS + 1)
        if abs(samples[i] - expected) > 1:
            raise ValueError(f"readings did not keep arriving before {markers[i][0]}")
    if (any(out for _, out in opened) or not opened[0][0] or not opened[2][0]
            or predictions[2] != predictions[1] or predictions[4] != predictions[3]
            or predictions[1] == 0 or predictions[3] == predictions[2]
            or any(opportunities[i] == 0 or opened[i][0] or not holds[i][0] for i in stops)
            or any(outputs[i] for i in (0, 2, 4))
            or reasons[0] != STALE_READING or reasons[4] != STALE_READING):
        raise ValueError("phase openings, predictions, holds or beam state failed")


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "prepare":
        prepare(Path(sys.argv[2]), Path(sys.argv[3]))
    elif len(sys.argv) == 3 and sys.argv[1] == "check":
        check(Path(sys.argv[2]))
    else:
        raise SystemExit("Usage: t11.py prepare EXPORT RUN or t11.py check RUN")
