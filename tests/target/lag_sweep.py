"""Vary the simulated tumour lag with the T6 predictor and window held fixed."""

import argparse
from pathlib import Path
import shlex
import sys

import numpy as np

from equal_duty import (STEP_NS, beam_steps, check_fixed_reference, in_window,
                        planning_window, replay_inputs)
from train import HORIZON_MS, HORIZON_STEPS, LEARN_STEPS, load_model, load_split, read_signal


LAGS_MS = (0, 100, 200, 300, 480)
STEP_MS = STEP_NS // 1_000_000


def tumour_at_arrival(mm, lag_ms):
    whole, fraction = divmod(lag_ms, STEP_MS)
    first = LEARN_STEPS + HORIZON_STEPS - whole
    delayed = mm[first:len(mm) - whole]
    if fraction == 0:
        return delayed
    previous = mm[first - 1:len(mm) - whole - 1]
    return delayed + (previous - delayed) * (fraction / STEP_MS)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dataset", type=Path)
    parser.add_argument("model", type=Path)
    parser.add_argument("runner", type=Path)
    args = parser.parse_args()
    history = load_model(args.model)
    totals = np.zeros((len(LAGS_MS), 2, 2), dtype=np.int64)
    patients = set()
    used = 0
    tests = load_split(args.dataset)["test"]
    for trace in tests:
        mm = read_signal(trace)
        if len(mm) <= LEARN_STEPS + HORIZON_STEPS:
            continue
        low, high = planning_window(mm)
        if low == high:
            continue
        measured, eligible, forecast = replay_inputs(args.runner, history, mm, low, high)
        baseline = eligible & in_window(measured, low, high)
        predicted = baseline & in_window(forecast, low, high)
        for row, lag in zip(totals, LAGS_MS):
            inside = in_window(tumour_at_arrival(mm, lag), low, high)
            row[0] += beam_steps(baseline, inside)
            row[1] += beam_steps(predicted, inside)
        patients.add(trace.patient)
        used += 1

    check_fixed_reference(*totals[0])
    print(f"$ python -B {shlex.join(['tests/target/lag_sweep.py', *sys.argv[1:]])}")
    print(f"Data: RespDB full export. {used}/{len(tests)} T6 test traces, {len(patients)} patients.")
    print(f"Beam delay and forecast horizon: {HORIZON_MS} ms in every row. "
          f"Straight line history: {history} samples.")
    print("Same decision and scoring window in both arms: 5th to 45th percentile of the first 20 s.")
    print("Tumour lag shifts the chest signal used to score each delivered beam step. "
          "Between samples, use linear interpolation.")
    print("T6 reference: 0 ms tumour lag and 480 ms beam delay. "
          "The 480 ms tumour lag row is a separate case.")
    print("Tumour lag (ms) | Off inside (s) | Off outside (s) | Off outside (%) | "
          "On inside (s) | On outside (s) | On outside (%)")
    shares = totals[:, :, 1] / totals.sum(axis=2)
    seconds = totals * STEP_NS / 1e9
    for lag, (off, on), (off_share, on_share) in zip(LAGS_MS, seconds, shares):
        print(f"{lag:15} | {off[0]:14.2f} | {off[1]:15.2f} | {off_share:15.2%} | "
              f"{on[0]:13.2f} | {on[1]:14.2f} | {on_share:14.2%}")
    worst_off, worst_on = shares.argmax(axis=0)
    print(f"Worst outside share: prediction off {shares[worst_off, 0]:.2%} at "
          f"{LAGS_MS[worst_off]} ms; prediction on {shares[worst_on, 1]:.2%} at "
          f"{LAGS_MS[worst_on]} ms.")


if __name__ == "__main__":
    main()
