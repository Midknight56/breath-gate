"""Inspect RespDB or export traces from the verified release."""

import argparse
from collections import Counter
from contextlib import closing
import csv
from dataclasses import dataclass
from hashlib import file_digest, sha256
from io import BytesIO
from pathlib import Path
import sqlite3
import sys
from tempfile import TemporaryDirectory


EXPECTED_MD5 = "3cca57d393d5be55d803db70ade9c5b5"
# Nominal rate and median source interval in seconds.
SUPPORTED = {"4DCT": (25, 0.040), "LINAC": (66, 0.015)}
GATE_PER_RATE = 100


@dataclass(frozen=True)
class Signal:
    id: int
    patient: int
    rate: int
    count: int

    @property
    def path(self):
        return f"traces/{self.id}.txt"


def open_readonly(database):
    uri = database.resolve().as_uri() + "?mode=ro"
    return closing(sqlite3.connect(uri, uri=True))


def show_tables(database):
    with open_readonly(database) as db:
        names = db.execute(
            "SELECT name FROM sqlite_schema WHERE type = 'table' "
            "AND substr(name, 1, 7) != 'sqlite_' ORDER BY name"
        )
        print("table\trows")
        for (name,) in names:
            quoted = '"' + name.replace('"', '""') + '"'
            count, = db.execute(f"SELECT COUNT(*) FROM {quoted}").fetchone()
            print(f"{name}\t{count}")


def read_split(path):
    membership = {}
    with path.open(encoding="utf-8", newline="") as stream:
        rows = csv.reader(stream, delimiter="\t")
        if next(rows, None) != ["patient", "set"]:
            raise ValueError("expected patient and set columns")
        for row in rows:
            if len(row) != 2 or not row[0] or row[1] not in {"train", "test"}:
                raise ValueError(f"invalid patient row {rows.line_num}")
            patient, group = row
            if patient in membership:
                raise ValueError(f"duplicate patient {patient}")
            membership[patient] = group
    return membership


def write_table(path, header, rows):
    with path.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
        writer.writerow(header)
        writer.writerows(rows)


def rank(kind, identity):
    return sha256(f"breath-gate-v1:{kind}:{identity}".encode("ascii")).digest()


def write_trace(folder, signal, positions):
    header = (f"# patient={signal.patient}\n# signal={signal.id}\n"
              f"# rate_hz={signal.rate}\n# source=RespDB\n")
    with (folder / signal.path).open("w", encoding="utf-8", newline="\n") as stream:
        stream.write(header)
        stream.writelines(f"{value:.17g}\n" for value in positions)


def decode_positions(blob, interval, np, pd):
    frame = pd.read_pickle(BytesIO(blob), compression=None)
    if not isinstance(frame, pd.DataFrame) or len(frame) < 2:
        return None
    if not {"amplitude", "time"} <= set(frame.columns):
        return None
    positions = frame["amplitude"].to_numpy(dtype=np.float64) * 10
    times = frame["time"].to_numpy(dtype=np.float64)
    gaps = np.diff(times)
    if (not np.isfinite(positions).all() or not np.isfinite(times).all()
            or not (gaps > 0).all() or not np.isclose(np.median(gaps), interval, atol=1e-6)):
        return None
    return positions


def collect_signals(db, folder, export_all, np, pd):
    signals = []
    skipped = Counter()
    for signal_id, patient, modality, corrupt, blob in db.execute(
        "SELECT s.id, p.id, s.modality, s.is_corrupted, s.df_signal FROM signal s "
        "LEFT JOIN researchnumber r ON r.id=s.research_number_id "
        "LEFT JOIN patient p ON p.id=r.patient_id ORDER BY s.id"
    ):
        if patient is None or corrupt != 0 or modality not in SUPPORTED or blob is None:
            skipped["source metadata"] += 1
            continue
        rate, interval = SUPPORTED[modality]
        positions = decode_positions(blob, interval, np, pd)
        if positions is None:
            skipped["signal values or cadence"] += 1
            continue
        signal = Signal(signal_id, patient, rate, len(positions))
        signals.append(signal)
        if export_all:
            write_trace(folder, signal, positions)
    return signals, skipped


def write_dataset(db, folder, export_all, np, pd):
    (folder / "traces").mkdir()
    signals, skipped = collect_signals(db, folder, export_all, np, pd)
    patients = sorted({signal.patient for signal in signals})
    ranked = sorted(patients, key=lambda patient: (rank("patient", patient), patient))
    train = set(ranked[:len(ranked) * 2 // 5])
    write_table(folder / "split.tsv", ("patient", "set"),
                ((patient, "train" if patient in train else "test") for patient in patients))
    membership = read_split(folder / "split.tsv")

    gate = []
    for rate, interval in SUPPORTED.values():
        eligible = (signal for signal in signals
                    if signal.rate == rate and membership[str(signal.patient)] == "test")
        chosen = sorted(eligible, key=lambda signal: (rank("signal", signal.id), signal.id))
        if len(chosen) < GATE_PER_RATE:
            raise ValueError(f"fewer than {GATE_PER_RATE} usable test signals at rate {rate}")
        for signal in chosen[:GATE_PER_RATE]:
            if not export_all:
                blob, = db.execute("SELECT df_signal FROM signal WHERE id=?", (signal.id,)).fetchone()
                positions = decode_positions(blob, interval, np, pd)
                write_trace(folder, signal, positions)
            gate.append(signal)

    header = ("signal", "patient", "set", "rate_hz", "samples", "path")
    for name, selection in (("signals.tsv", signals), ("gate.tsv", gate)):
        write_table(folder / name, header,
                    ((signal.id, signal.patient, membership[str(signal.patient)],
                      signal.rate, signal.count, signal.path) for signal in selection))
    counts = Counter(membership[str(signal.patient)] for signal in signals)
    return (f"Train: {len(train)} patients, {counts['train']} usable signals. "
            f"Test: {len(patients) - len(train)} patients, {counts['test']} usable signals.\n"
            f"Fixed gate list: {len(gate)} signals. Excluded: {sum(skipped.values())} signals "
            f"({skipped['source metadata']} from source records, "
            f"{skipped['signal values or cadence']} from sample checks).")


def export_dataset(database, output, export_all):
    with database.open("rb") as stream:
        if file_digest(stream, "md5").hexdigest() != EXPECTED_MD5:
            raise ValueError("database checksum differs from the published file")
    try:
        import numpy as np
        import pandas as pd
    except ImportError as error:
        raise ValueError("export requires numpy and pandas") from error
    if output.exists():
        raise ValueError(f"output already exists: {output}")
    output.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=output.parent) as temp:
        folder = Path(temp) / "dataset"
        folder.mkdir()
        with open_readonly(database) as db:
            db.execute("BEGIN")
            summary = write_dataset(db, folder, export_all, np, pd)
        folder.rename(output)
    print(summary)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    if len(sys.argv) > 1 and sys.argv[1] == "export":
        parser.prog += " export"
        parser.add_argument("database", type=Path)
        parser.add_argument("output", type=Path)
        parser.add_argument("--all", action="store_true", help="write all usable series")
        args = parser.parse_args(sys.argv[2:])
    else:
        parser.epilog = "Use the export command to write traces and patient lists."
        parser.add_argument("database", type=Path)
        args = parser.parse_args()
    try:
        if hasattr(args, "output"):
            export_dataset(args.database, args.output, args.all)
        else:
            show_tables(args.database)
    except (OSError, sqlite3.Error, ValueError) as error:
        parser.exit(1, f"{args.database}: {error}\n")


if __name__ == "__main__":
    main()
