"""Check real trace forecast parity and replay both model files through the C gate."""

import argparse
from pathlib import Path
import shlex
import subprocess
import sys
from tempfile import TemporaryDirectory

import numpy as np

from equal_duty import (
    HORIZON_STEPS, LEARN_STEPS, STEP_NS, beam_steps, check_fixed_reference,
    in_window, load_split, matching_padding, planning_window, read_signal,
)

from train import LAGS, linear_forecast


def run(runner, mode, model, mm, low, high, *options):
    return subprocess.run([runner, str(mode), model, str(low), str(high), *options],
                          input=mm.tobytes(), capture_output=True)


def replay(runner, mode, model, mm, low, high, *options):
    result = run(runner, mode, model, mm, low, high, *options)
    if result.returncode:
        raise ValueError(f"C replay ({mode}, {model}) exited {result.returncode}: "
                         f"{result.stderr.decode(errors='replace').strip()}")
    return result.stdout


def check_model_files(runner, line, trained, mm, low, high, scratch):
    lines = trained.read_text(encoding="ascii").splitlines()
    header = lines[0]
    weights = " ".join(lines[1:]).split()
    assert header == f"BG_PREDICTOR_0.2 480 linear {LAGS}" and len(weights) == LAGS
    old = line.read_text(encoding="ascii")
    bad = scratch / "invalid-predictor.model"
    for description, contents in {
        "unknown version": header.replace("0.2", "0.3") + "\n" + " ".join(weights),
        "unknown model": header.replace("linear", "other") + "\n" + " ".join(weights),
        "bad delay": header.replace("480", "4294967296") + "\n" + " ".join(weights),
        "bad lag count": header.replace("32", "31") + "\n" + " ".join(weights),
        "missing weight": header + "\n" + " ".join(weights[:-1]),
        "bad weight": header + "\n" + " ".join(weights[:-1]) + " NaN",
        "infinite weight": header + "\n" + " ".join(weights[:-1]) + " Inf",
        "extra weight": header + "\n" + " ".join(weights) + " 0",
        "extra text": header + "\n" + " ".join(weights) + " trailing",
        "embedded NUL": header + "\n" + " ".join(weights) + "\0",
        "joined fields": header.replace("linear ", "linear") + "\n" + " ".join(weights),
        "legacy extra text": old + "trailing",
        "legacy negative delay": old.replace(" 480 ", " -480 "),
    }.items():
        bad.write_text(contents, encoding="ascii")
        result = run(runner, "decisions", bad, mm, low, high)
        if result.returncode != 2 or b"Usage:" not in result.stderr:
            raise ValueError(f"C loader accepted or mishandled {description}")
    print("Model files: both versions loaded. 13 malformed files rejected with usage.")


def compare(args):
    tests = []
    baseline = np.zeros(2, dtype=np.int64)
    fixed = np.zeros((2, 4), dtype=np.int64)
    candidates = [[], []]
    models = (args.line, args.trained)
    weights = np.loadtxt(args.trained, skiprows=1, ndmin=1)
    max_error = 0.0
    forecast_count = 0
    origins = slice(LEARN_STEPS, -HORIZON_STEPS)
    for trace in load_split(args.dataset)["test"]:
        mm = read_signal(trace)
        if len(mm) <= LEARN_STEPS + HORIZON_STEPS:
            continue
        low, high = planning_window(mm)
        if low == high:
            continue
        tests.append((trace.patient, mm, low, high))
        reply = replay(args.runner, "decisions", args.trained, mm, low, high)
        eligible, forecast = np.frombuffer(reply, dtype=np.float64).reshape(-1, 2).T
        expected = linear_forecast(mm, weights)
        ready = np.isfinite(expected)
        if forecast.shape != expected.shape or not np.array_equal(np.isfinite(forecast), ready):
            raise ValueError(f"C forecast ready steps differ on signal {trace.signal}")
        max_error = max(max_error, float(np.max(np.abs(forecast[ready] - expected[ready]))))
        forecast_count += np.count_nonzero(ready)
        arrive = mm[LEARN_STEPS + HORIZON_STEPS:]
        baseline += beam_steps(eligible[origins].astype(bool) & in_window(mm[origins], low, high),
                               in_window(arrive, low, high))
        for i, model in enumerate(models):
            same = replay(args.runner, 0, model, mm, low, high, "open-steps")
            fixed[i] += tuple(map(int, same.split()))
            need = replay(args.runner, "thresholds", model, mm, low, high)
            candidates[i].append(np.frombuffer(need, dtype=np.float64))

    if len(tests) != 1147 or max_error >= 1e-6:
        raise ValueError(f"Forecast parity failed: {len(tests)} traces, max error {max_error:.12g} mm")
    _, mm, low, high = tests[0]
    with TemporaryDirectory(dir=args.trained.parent) as scratch:
        check_model_files(args.runner, *models, mm, low, high, Path(scratch))
    print(f"Forecast parity: {forecast_count:,} readings, max absolute difference {max_error:.12g} mm.")
    print(f"C replay: {len(tests):,} held out traces, {len({patient for patient, *_ in tests})} "
          "patients, 480 ms delay. Each reading is 40 ms.")
    print("Open steps use the current reading and the decision window. Beam time uses the "
          "reading 480 ms later and the original window.")
    check_fixed_reference(baseline, fixed[0, :2] // STEP_NS)
    target_in = int(baseline[0]) * STEP_NS
    for i, (name, model) in enumerate(zip(("Straight line", "Trained linear"), models)):
        padding = matching_padding(np.concatenate(candidates[i]), baseline[0])
        matched = np.zeros(4, dtype=np.int64)
        for _, mm, low, high in tests:
            result = replay(args.runner, padding, model, mm, low, high, "open-steps")
            matched += tuple(map(int, result.split()))
        same_in, same_out, same_open_in, same_open_out = fixed[i]
        matched_in, matched_out, open_in, open_out = matched
        if same_open_out or open_out or not same_open_in or not open_in:
            raise ValueError(f"{name}: gate opening check failed")
        if matched_in != target_in:
            raise ValueError(f"{name}: matched {matched_in} ns, expected {target_in} ns")
        print(f"{name}: same window {same_open_in:,} open steps inside, {same_open_out} outside. "
              f"Delayed time {same_in / 1e9:,.2f} s inside, {same_out / 1e9:,.2f} s outside.")
        print(f"{name}: matched window +{padding:.8f} mm each edge, {open_in:,} open steps inside, "
              f"{open_out} outside. Delayed time {matched_in / 1e9:,.2f} s inside, "
              f"{matched_out / 1e9:,.2f} s outside.")
        expected_out = (12_097_400_000_000, 11_310_240_000_000)[i]
        if matched_out != expected_out:
            raise ValueError(f"{name}: matched outside {matched_out} ns, expected {expected_out} ns")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dataset", type=Path)
    parser.add_argument("line", type=Path)
    parser.add_argument("trained", type=Path)
    parser.add_argument("runner", type=Path)
    args = parser.parse_args()
    args.runner = args.runner.resolve()
    print(f"$ python -B {shlex.join(sys.argv)}", flush=True)
    try:
        compare(args)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
