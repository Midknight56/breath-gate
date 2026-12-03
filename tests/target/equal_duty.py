"""Replay the predictor at the same simulated inside time as the baseline."""

import argparse
from decimal import Decimal
from pathlib import Path
import re
import subprocess
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "src" / "predictor"))
from train import HORIZON_STEPS, LEARN_STEPS, load_model, load_split, read_signal


STEP_NS = 40_000_000
T6_PACKAGE = Path(__file__).resolve().parents[2] / "src" / "predictor" / "t6-after.txt"


def planning_window(mm):
    return np.quantile(mm[:LEARN_STEPS], [0.05, 0.45])


def replay_inputs(runner, history, mm, low, high):
    """Read the C gate's window independent decisions and the C forecast."""
    result = subprocess.run([str(runner.resolve()), "decisions", str(history), str(low), str(high)],
                            input=mm.tobytes(), capture_output=True, check=True)
    allowed, forecast = np.frombuffer(result.stdout, dtype=np.float64).reshape(len(mm), 2).T
    origins = slice(LEARN_STEPS, -HORIZON_STEPS)
    return mm[origins], allowed[origins].astype(bool), forecast[origins]


def in_window(mm, low, high):
    return (mm >= low) & (mm <= high)


def beam_steps(allow, inside):
    return np.count_nonzero(allow & inside), np.count_nonzero(allow & ~inside)


def check_fixed_reference(baseline, predicted):
    report = T6_PACKAGE.read_text(encoding="utf-8")
    for arm, steps in (("no prediction", baseline), ("prediction on", predicted)):
        expected = package_totals(report, arm)
        actual = tuple(int(count) * STEP_NS for count in steps)
        if actual != expected:
            raise ValueError(f"T6 {arm} totals differ in ns: {actual} vs {expected}")


def matching_padding(thresholds, target_steps):
    if not 0 < target_steps <= len(thresholds):
        raise ValueError("padding cannot match the baseline inside time")
    index = target_steps - 1
    if target_steps == len(thresholds):
        return float(thresholds.max()) + 1
    ranked = np.partition(thresholds, (index, index + 1))
    low, high = ranked[index:index + 2]
    if low == high:
        raise ValueError("padding cannot match the baseline inside time at a tied cutoff")
    return float(low + (high - low) / 2)


def package_totals(report, arm):
    line = re.search(rf"^Model beam time, {arm}: ([0-9.]+) s inside, ([0-9.]+) s outside\.$",
                     report, re.MULTILINE)
    if line is None:
        raise ValueError(f"missing predictor package totals for {arm}")
    return tuple(int(Decimal(value) * 10**9) for value in line.groups())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dataset", type=Path)
    parser.add_argument("model", type=Path)
    parser.add_argument("runner", type=Path)
    parser.add_argument("package_log", type=Path)
    args = parser.parse_args()
    report = args.package_log.read_text(encoding="utf-8")
    off_in, off_out = package_totals(report, "no prediction")
    on_in, on_out = package_totals(report, "prediction on")
    if off_in % STEP_NS:
        raise ValueError("baseline inside time is not a whole replay step")
    history = load_model(args.model)

    def evaluate(mode, trace):
        low, high, samples = trace
        return subprocess.run([args.runner.resolve(), str(mode), str(history), str(low), str(high)],
                              input=samples, capture_output=True, check=True).stdout

    traces = []
    patients = set()
    fixed = np.zeros(2, dtype=np.int64)
    candidates = []
    test_set = load_split(args.dataset)["test"]
    for trace in test_set:
        mm = read_signal(trace)
        if len(mm) <= LEARN_STEPS + HORIZON_STEPS:
            continue
        low, high = planning_window(mm)
        if low == high:
            continue
        recording = low, high, mm.tobytes()
        traces.append(recording)
        patients.add(trace.patient)
        fixed += tuple(map(int, evaluate(0, recording).split()))
        candidates.append(np.frombuffer(evaluate("thresholds", recording), dtype=np.float64))
    if tuple(fixed) != (on_in, on_out):
        raise ValueError("unwidened replay differs from the predictor package")

    padding = matching_padding(np.concatenate(candidates), off_in // STEP_NS)
    matched = np.zeros(2, dtype=np.int64)
    for trace in traces:
        matched += tuple(map(int, evaluate(padding, trace).split()))
    matched_in, matched_out = matched
    if matched_in != off_in:
        raise ValueError(f"replay matched {matched_in // STEP_NS} of {off_in // STEP_NS} inside steps")
    print(f"T6: {len(traces)} of {len(test_set)} test traces, {len(patients)} patients, 480 ms delay.")
    print(f"T6: With the same window, prediction changed inside time from {off_in / 1e9:.2f} s to "
          f"{on_in / 1e9:.2f} s and outside time from {off_out / 1e9:.2f} s to {on_out / 1e9:.2f} s.")
    print(f"T6: With {padding:.8f} mm added to each decision window edge, prediction held inside "
          f"time at {off_in / 1e9:.2f} s and changed outside time from {off_out / 1e9:.2f} s "
          f"to {matched_out / 1e9:.2f} s.")


if __name__ == "__main__":
    main()
