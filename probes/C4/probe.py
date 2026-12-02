import argparse
from contextlib import closing
import io
import math
from pathlib import Path
import random
import sqlite3

import numpy as np
import pandas as pd


HORIZON_SECONDS = 0.5
HISTORIES = range(8, 33)
PATIENTS_PER_SET = 10
SEED = 4


def select_signals(db):
    choices = db.execute("""
        SELECT researchnumber.patient_id, MIN(signal.id)
        FROM signal
        JOIN researchnumber ON researchnumber.id = signal.research_number_id
        WHERE signal.modality = 'LINAC' AND signal.is_corrupted = 0
        GROUP BY researchnumber.patient_id
        ORDER BY researchnumber.patient_id
    """).fetchall()
    if len(choices) < 2 * PATIENTS_PER_SET:
        raise ValueError("Need at least 20 patients with eligible traces")
    random.Random(SEED).shuffle(choices)
    return choices[:PATIENTS_PER_SET], choices[PATIENTS_PER_SET:2 * PATIENTS_PER_SET]


def read_trace(db, signal):
    (blob,) = db.execute("SELECT df_signal FROM signal WHERE id = ?", (signal,)).fetchone()
    # Only read the verified RespDB file. Pickled objects can run code when loaded.
    frame = pd.read_pickle(io.BytesIO(blob))
    seconds = frame["time"].to_numpy(dtype=float)
    position_mm = 10 * frame["amplitude"].to_numpy(dtype=float)
    if seconds.size:
        repeated = (np.diff(seconds) == 0) & (np.diff(position_mm) == 0)
        keep = np.r_[True, ~repeated]
        seconds, position_mm = seconds[keep], position_mm[keep]
    if (len(seconds) < HISTORIES[-1]
            or not np.isfinite(seconds).all()
            or not np.isfinite(position_mm).all()
            or not (np.diff(seconds) > 0).all()
            or seconds[HISTORIES[-1] - 1] + HORIZON_SECONDS > seconds[-1]):
        raise ValueError(f"Invalid samples or too little history in signal {signal}")
    return seconds, position_mm


def score_targets(seconds, position_mm, history):
    stop = np.searchsorted(seconds + HORIZON_SECONDS, seconds[-1], side="right")
    origins = np.arange(history - 1, stop)
    target_times = seconds[origins] + HORIZON_SECONDS
    return origins, position_mm[origins], np.interp(target_times, seconds, position_mm)


def predict(seconds, position_mm, origins, history):
    indices = np.asarray(origins)[:, None] + np.arange(1 - history, 1)
    window_times = seconds[indices] - seconds[indices[:, -1], None]
    window_positions = position_mm[indices]
    mean_time = window_times.mean(axis=1)
    mean_position = window_positions.mean(axis=1)
    centered_time = window_times - mean_time[:, None]
    centered_position = window_positions - mean_position[:, None]
    slope = (centered_time * centered_position).sum(axis=1) / (centered_time**2).sum(axis=1)
    return mean_position + slope * (HORIZON_SECONDS - mean_time)


def squared_error(prediction, future):
    return float(np.square(prediction - future).sum())


def tune_history(traces):
    # Use the same forecast origins for every candidate history.
    errors = dict.fromkeys(HISTORIES, 0.0)
    for seconds, position_mm in traces:
        origins, _, future = score_targets(seconds, position_mm, HISTORIES[-1])
        for history in HISTORIES:
            forecast = predict(seconds, position_mm, origins, history)
            errors[history] += squared_error(forecast, future)
    return min(errors, key=errors.get)


def run_check(db):
    fit, test = select_signals(db)
    history = tune_history([read_trace(db, signal) for _, signal in fit])
    print("Fit patient/signal:", ", ".join(f"{patient}/{signal}" for patient, signal in fit))
    print(f"Chosen history: {history} samples")
    print()
    print("| Test patient | Signal | Forecasts | No prediction RMSE (mm) | Linear RMSE (mm) |")
    print("| --- | --- | ---: | ---: | ---: |")
    total_count = better = 0
    total_current_error = total_linear_error = 0.0
    for patient, signal in test:
        seconds, position_mm = read_trace(db, signal)
        origins, current, future = score_targets(seconds, position_mm, history)
        forecast = predict(seconds, position_mm, origins, history)
        current_error = squared_error(current, future)
        linear_error = squared_error(forecast, future)
        count = len(origins)
        print(f"| {patient} | {signal} | {count:,} | {math.sqrt(current_error / count):.3f} "
              f"| {math.sqrt(linear_error / count):.3f} |")
        total_current_error += current_error
        total_linear_error += linear_error
        total_count += count
        better += linear_error < current_error

    print(f"| Pooled | | {total_count:,} | {math.sqrt(total_current_error / total_count):.3f} "
          f"| {math.sqrt(total_linear_error / total_count):.3f} |")
    print(f"Linear was better on {better}/{len(test)} traces ({better / len(test):.0%}).")
    passed = total_linear_error < total_current_error
    print("PASS" if passed else "FAIL")
    return passed


def main():
    parser = argparse.ArgumentParser(description="Check a 500 ms breath forecast on verified RespDB data.")
    parser.add_argument("database", type=Path)
    args = parser.parse_args()
    uri = f"{args.database.resolve().as_uri()}?mode=ro"
    with closing(sqlite3.connect(uri, uri=True)) as db:
        return 0 if run_check(db) else 1


if __name__ == "__main__":
    raise SystemExit(main())
