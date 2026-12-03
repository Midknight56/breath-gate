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


SOURCE_RATE = 66


def prepare(database, work, rate=SOURCE_RATE):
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
    real = np.interp(2 + np.arange(22 * SOURCE_RATE) / SOURCE_RATE, time, mm)
    centre = (np.percentile(real, 5) + np.percentile(real, 95)) / 2
    real -= centre
    if not (np.any(np.abs(real) > 3) and np.any(np.abs(real) < 2)):
        raise ValueError("The console needs movement both inside and outside its window")
    continuation = np.linspace(real[-1], 0, 2 * SOURCE_RATE, endpoint=False)
    replay = np.concatenate([real, continuation, np.zeros(40 * SOURCE_RATE)])
    if rate != SOURCE_RATE:
        # Keep the same centred waveform and duration for both film arms.
        sample_at = np.arange(len(replay) * rate // SOURCE_RATE) * (SOURCE_RATE / rate)
        replay = np.interp(sample_at, np.arange(len(replay)), replay)
    with (work / "console-trace.txt").open("w", encoding="ascii") as file:
        file.write(f"# patient=film\n# signal=breathing\n# rate_hz={rate}\n# source=RespDB\n")
        np.savetxt(file, replay, fmt="%.9g")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("database", type=Path)
    parser.add_argument("work", type=Path)
    parser.add_argument("--rate", type=int, choices=(25, SOURCE_RATE), default=SOURCE_RATE)
    args = parser.parse_args()
    prepare(args.database, args.work, args.rate)
