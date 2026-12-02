"""Inspect the published RespDB file and export two complete traces."""

from collections import Counter
from contextlib import closing
from hashlib import file_digest
from io import BytesIO
from pathlib import Path
import sqlite3
import sys

import numpy as np
import pandas as pd


EXPECTED_MD5 = "3cca57d393d5be55d803db70ade9c5b5"
TRACES = {1286: ("treatment-66.txt", "LINAC", 66), 1728: ("planning-25.txt", "4DCT", 25)}


def show_tables(db):
    for (table,) in db.execute("SELECT name FROM sqlite_schema WHERE type='table' ORDER BY name"):
        count, = db.execute(f'SELECT count(*) FROM "{table}"').fetchone()
        columns = (f"{name} {kind}" for _, name, kind, *_ in db.execute(f'PRAGMA table_info("{table}")'))
        print(f"{table} | {count} | {', '.join(columns)}")
    patients, = db.execute(
        "SELECT count(DISTINCT p.id) FROM signal s "
        "JOIN researchnumber r ON r.id=s.research_number_id "
        "JOIN patient p ON p.id=r.patient_id"
    ).fetchone()
    print(f"Distinct patients linked to signals: {patients}")


def export_trace(signal_id, name, modality, rate, step_ms, amplitude):
    path = Path(__file__).with_name(name)
    header = (
        "# RespDB 1.0.1, Wimmert, Madesta, Gauer and Werner (2024).\n"
        "# Dataset: https://doi.org/10.25592/uhhfdm.17691\n"
        "# Licence: https://creativecommons.org/licenses/by/4.0/\n"
        "# Paper: Wimmert, Nielsen, Madesta, Gauer, Hofmann and Werner (2024), "
        "https://doi.org/10.1002/mp.17038\n"
        f"# Signal {signal_id}, {modality}. {len(amplitude)} samples.\n"
        f"# Median source interval {step_ms:g} ms. Playback {rate} samples per second.\n"
        "# One value in mm per line, converted from cm. All source samples in order.\n"
    )
    content = header + "".join(f"{value:.12g}\n" for value in amplitude * 10)
    encoded = content.encode("ascii")
    if len(encoded) >= 1_000_000:
        raise ValueError(f"{name} exceeds the fixture size limit")
    path.write_bytes(encoded)
    print(f"Export {name}: {len(amplitude)} samples, {len(encoded)} bytes, "
          f"median source interval {step_ms:g} ms")


def inspect_signals(db):
    counts = Counter()
    for signal_id, modality, corrupted, blob in db.execute(
        "SELECT id, modality, is_corrupted, df_signal FROM signal ORDER BY id"
    ):
        frame = pd.read_pickle(BytesIO(blob), compression=None)
        intervals = frame.time.diff().iloc[1:].dropna()
        step_ms = round(float(intervals.median()) * 1000, 3) if len(intervals) else None
        counts[modality, step_ms, corrupted] += 1
        if signal_id not in TRACES:
            continue
        name, expected_modality, rate = TRACES[signal_id]
        amplitude = frame.amplitude.to_numpy()
        if corrupted or modality != expected_modality or not np.isfinite(amplitude).all():
            raise ValueError(f"Unexpected source data for signal {signal_id}")
        print(f"Signal {signal_id} fields: {frame.dtypes.to_dict()}")
        export_trace(signal_id, name, modality, rate, step_ms, amplitude)

    for (modality, step_ms, corrupted), count in sorted(
        counts.items(), key=lambda item: (item[0][0], item[0][1] or 0, item[0][2])
    ):
        print(f"{modality} | median interval ms {step_ms} | corrupt {corrupted} | {count}")


def main(database):
    path = Path(database).resolve(strict=True)
    with path.open("rb") as source:
        digest = file_digest(source, "md5").hexdigest()
    if digest != EXPECTED_MD5:
        raise ValueError("The database checksum differs from the published file")
    print(f"RespDB: {path.stat().st_size} bytes, MD5 {digest}")
    with closing(sqlite3.connect(f"{path.as_uri()}?mode=ro", uri=True)) as db:
        show_tables(db)
        inspect_signals(db)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: python respdb.py PUBLISHED_RESPDB_FILE")
    main(sys.argv[1])
