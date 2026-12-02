# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Prepare film inputs from one recording in the verified database."""

import argparse
from contextlib import closing
from io import BytesIO
from pathlib import Path
import sqlite3

import numpy as np
import pandas as pd


def prepare(database, work):
    with closing(sqlite3.connect(f"{database.resolve().as_uri()}?mode=ro", uri=True)) as db:
        modality, corrupted, blob = db.execute(
            "SELECT modality, is_corrupted, df_signal FROM signal WHERE id = 866"
        ).fetchone()
    frame = pd.read_pickle(BytesIO(blob), compression=None)
    time = frame.time.to_numpy(dtype=float)
    time -= time[0]
    mm = frame.amplitude.to_numpy(dtype=float) * 10
    if (modality != "LINAC" or corrupted or not np.isfinite(time).all()
            or not np.isfinite(mm).all() or not np.all(np.diff(time) > 0)
            or not np.isclose(np.median(np.diff(time)), 0.015, atol=1e-6) or time[-1] < 26):
        raise ValueError("Unexpected source breathing trace")

    # Centre the recorded range. Keep the amplitude in millimetres.
    real = np.interp(2 + np.arange(22 * 66) / 66, time, mm)
    centre = (np.percentile(real, 5) + np.percentile(real, 95)) / 2
    real -= centre
    if not (np.any(np.abs(real) > 3) and np.any(np.abs(real) < 2)):
        raise ValueError("The console needs movement both inside and outside its window")
    continuation = np.linspace(real[-1], 0, 132, endpoint=False)
    replay = np.concatenate([real, continuation, np.zeros(40 * 66)])
    with (work / "console-trace.txt").open("w", encoding="ascii") as file:
        file.write("# patient=film\n# signal=breathing\n# rate_hz=66\n# source=RespDB\n")
        np.savetxt(file, replay, fmt="%.9g")

    model = np.interp(2 + np.arange(22 * 24) / 24, time, mm) - centre
    model *= 2.1 / np.max(np.abs(model))
    for start in range(len(model) - 241):
        steps = model[start:start + 242]
        inside = np.abs(steps[:-2] * 0.8) <= 0.75
        if inside[:6].all() and np.count_nonzero(inside) >= 24 and np.count_nonzero(~inside) >= 24:
            np.savetxt(work / "chest.txt", steps, fmt="%.12g")
            return
    raise ValueError("No ten second cut shows the needed motion and beam changes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("database", type=Path)
    parser.add_argument("work", type=Path)
    args = parser.parse_args()
    prepare(args.database, args.work)
