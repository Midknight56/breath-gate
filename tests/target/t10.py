"""Align the guest journal to the real trace on the guest monotonic clock."""

import argparse
import csv
from math import isclose
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "src" / "predictor"))
from train import RATE, load_split, read_signal

STEP_NS = 1_000_000_000 // RATE
SIGNAL = 2264
SECONDS = 20


def prepare(dataset, work):
    traces = load_split(dataset)["test"]
    trace = next((entry for entry in traces if entry.signal == SIGNAL), None)
    if trace is None or trace.rate_hz != RATE:
        raise ValueError(f"missing held out {RATE} Hz signal {SIGNAL}")
    mm = read_signal(trace)[:SECONDS * RATE]
    if len(mm) != SECONDS * RATE:
        raise ValueError("trace is too short")
    mm -= np.percentile(mm, [5, 95]).mean()
    header = f"patient={trace.patient}\nsignal={trace.signal}\nrate_hz={RATE}\nsource=RespDB"
    np.savetxt(work / "trace.txt", mm, header=header, comments="# ", fmt="%.17g")
    print(f"T10: RespDB signal {trace.signal}, {len(mm)} readings at {RATE} per second. "
          "The trace is centred by its 5th and 95th percentiles.")


def open_steps(journal, start, inside):
    # At each tracker step, use the settled journal state after the reading.
    # Also count any opening written during that step, even if it closed again.
    rows = [tuple(map(int, row)) for row in csv.reader(journal)]
    if not rows:
        raise ValueError("empty gate journal")
    last_time, last_on = start, 0
    for time, on, reason in rows:
        if time < last_time or on != 1 - last_on or (reason == 0) != bool(on):
            raise ValueError(f"invalid journal transition: {(time, on, reason)}")
        if on and time >= start + len(inside) * STEP_NS:
            raise ValueError("journal records an opening after the trace")
        last_time, last_on = time, on
    if last_on:
        raise ValueError("the journal never closed the final permit")

    index = open_inside = open_outside = 0
    active = 0
    for step, in_window in enumerate(inside, 1):
        opened = False
        while index < len(rows) and rows[index][0] < start + step * STEP_NS:
            _, active, _ = rows[index]
            opened |= bool(active)
            index += 1
        if active or opened:
            open_inside += in_window
            open_outside += not in_window
    return open_inside, open_outside


def check(work):
    mm = np.loadtxt(work / "trace.txt")
    samples, forecasts, permits, capture, value, low, high, beam = (
        (work / "state.txt").read_text(encoding="ascii").split()
    )
    samples, forecasts, permits, capture, beam = map(int, (samples, forecasts, permits, capture, beam))
    value, low, high = map(float, (value, low, high))
    # The guest and host decimal readers can round the same trace value differently.
    if (samples != len(mm) or not isclose(value, mm[-1], rel_tol=0, abs_tol=1e-12)
            or beam or forecasts <= 0 or permits <= 0
            or (low, high) != (-3, 3) or capture <= (samples - 1) * STEP_NS):
        raise ValueError(f"unexpected guest state: {(samples, forecasts, permits, capture, value, low, high, beam)}")

    inside = (mm >= low) & (mm <= high)
    if inside.all() or not inside.any():
        raise ValueError("trace must cross the guest window")
    start = capture - (samples - 1) * STEP_NS
    with (work / "t10-journal.csv").open(encoding="ascii", newline="") as journal:
        opened_in, opened_out = open_steps(journal, start, inside)
    print(f"T10: Journal: {opened_in} open steps inside, {opened_out} outside. "
          f"{np.count_nonzero(~inside)} of {samples} readings outside. "
          f"{forecasts} predictions received, {permits} permits granted.")
    if opened_in == 0 or opened_out:
        raise ValueError("journal failed the open step check")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    prep = commands.add_parser("prepare")
    prep.add_argument("dataset", type=Path)
    prep.add_argument("work", type=Path)
    commands.add_parser("check").add_argument("work", type=Path)
    args = parser.parse_args()
    try:
        if args.command == "prepare":
            prepare(args.dataset, args.work)
        else:
            check(args.work)
    except (OSError, ValueError) as error:
        parser.exit(1, f"T10: {error}\n")


if __name__ == "__main__":
    main()
