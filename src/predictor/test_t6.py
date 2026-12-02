"""Check the dose model and forecast on the exported test patients."""

import argparse
from pathlib import Path
import random
import subprocess

import numpy as np

from train import (HORIZON_STEPS, LEARN_STEPS, SEED, forecast_errors, load_model,
                   load_split, read_signal)


def check_dose(replay, history, mm):
    low, high = np.quantile(mm[:LEARN_STEPS], [0.05, 0.45])
    if low == high:
        return None
    result = subprocess.run(
        [str(replay), "--dose", str(history), str(low), str(high)],
        input=mm.tobytes(), capture_output=True, check=True,
    )
    off_in, off_out, on_in, on_out = map(int, result.stdout.split())
    assert on_in <= off_in and on_out <= off_out, "prediction opened an extra dose step"
    return off_in, off_out, on_in, on_out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dataset", type=Path)
    parser.add_argument("model", type=Path)
    parser.add_argument("replay", type=Path)
    args = parser.parse_args()
    history = load_model(args.model)
    split = load_split(args.dataset)
    tests = list(split["test"])
    random.Random(SEED).shuffle(tests)
    ratios = []
    sums = np.zeros(4, dtype=np.int64)
    test_patients = set()
    improved = active = dose_signals = 0
    for trace in tests:
        mm = read_signal(trace)
        if len(mm) <= LEARN_STEPS + HORIZON_STEPS:
            continue
        error, baseline = forecast_errors(mm, trace.signal, history)
        if baseline > 0:
            ratios.append(np.sqrt(error / baseline))
        dose = check_dose(args.replay.resolve(), history, mm)
        if dose is None:
            continue
        test_patients.add(trace.patient)
        dose_signals += 1
        sums += dose
        improved += dose[3] < dose[1]
        active += dose[1] > 0

    print(f"Dose replay: {len(test_patients)} test patients, "
          f"{dose_signals}/{len(tests)} test signals, seed {SEED}, 480 ms in both arms.")
    off_in, off_out, on_in, on_out = sums
    print(f"Model beam time, no prediction: {off_in / 1e9:.2f} s inside, "
          f"{off_out / 1e9:.2f} s outside.")
    print(f"Model beam time, prediction on: {on_in / 1e9:.2f} s inside, "
          f"{on_out / 1e9:.2f} s outside.")
    assert off_out > 0 and on_in > 0 and on_out < off_out
    off_fraction = off_out / (off_in + off_out)
    on_fraction = on_out / (on_in + on_out)
    print(f"Outside share: {off_fraction:.2%} to {on_fraction:.2%}. "
          f"Outside time fell for {improved}/{active} signals with baseline outside time.")
    assert on_fraction < off_fraction
    q1, median, q3 = np.quantile(ratios, [0.25, 0.5, 0.75])
    print(f"Relative RMSE: median {median:.3f}, IQR {q3 - q1:.3f} "
          f"({len(ratios)} signals, current smoothed position = 1).")
    assert median < 1
    print("PASS: T6 outside dose and outside share fell on held out patients")


if __name__ == "__main__":
    main()
