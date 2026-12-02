"""Check the patient split and the fixed gate export."""

import argparse
import csv
from hashlib import sha256
import math
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


def rows(path):
    with path.open(encoding="utf-8", newline="") as stream:
        return list(csv.DictReader(stream, delimiter="\t"))


class SplitTest(unittest.TestCase):
    def test_duplicate_patient(self):
        from respdb_tables import read_split

        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "split.tsv"
            path.write_text("patient\tset\n101\ttrain\n102\ttest\n", encoding="utf-8")
            self.assertEqual(read_split(path), {"101": "train", "102": "test"})
            for membership in ("train", "test"):
                with self.subTest(membership=membership):
                    path.write_text(f"patient\tset\n101\ttrain\n101\t{membership}\n",
                                    encoding="utf-8")
                    with self.assertRaisesRegex(ValueError, "duplicate patient 101"):
                        read_split(path)


def check_export(database, directory):
    output = directory / "dataset"
    command = [sys.executable, str(Path(__file__).with_name("respdb_tables.py")),
               "export", str(database), str(output)]
    result = subprocess.run(command, capture_output=True, text=True)
    assert result.returncode == 0, result.stderr.strip()
    from respdb_tables import read_split

    print(result.stdout, end="")
    gate = rows(output / "gate.tsv")
    signals = rows(output / "signals.tsv")
    patients = read_split(output / "split.tsv")
    train = {patient for patient, group in patients.items() if group == "train"}
    test = {patient for patient, group in patients.items() if group == "test"}
    assert train and test and train.isdisjoint(test)
    assert set(patients) == {row["patient"] for row in signals}
    assert all(patients[row["patient"]] == row["set"] for row in signals)
    assert len({row["signal"] for row in signals}) == len(signals)
    assert sum(row["set"] == "test" for row in signals) > 1000
    assert len(gate) == len({row["signal"] for row in gate}) == 200
    assert {row["rate_hz"] for row in gate} == {"25", "66"}
    by_id = {row["signal"]: row for row in signals}
    waveforms = set()
    for row in gate:
        assert row == by_id[row["signal"]] and row["set"] == "test"
        path = output / row["path"]
        lines = path.read_text(encoding="utf-8").splitlines()
        assert lines[:4] == [
            f'# patient={row["patient"]}', f'# signal={row["signal"]}',
            f'# rate_hz={row["rate_hz"]}', "# source=RespDB",
        ]
        assert len(lines[4:]) == int(row["samples"]) >= 2
        assert all(math.isfinite(float(position)) for position in lines[4:])
        waveforms.add(sha256("\n".join(lines[4:]).encode("ascii")).digest())
    assert len(waveforms) == 200
    assert sum(1 for _ in (output / "traces").glob("*.txt")) == 200

    repeat = directory / "repeat"
    subprocess.run([*command[:-1], str(repeat)], check=True, capture_output=True, text=True)
    for name in ["gate.tsv", "split.tsv", "signals.tsv", *(row["path"] for row in gate)]:
        assert (output / name).read_bytes() == (repeat / name).read_bytes(), name
    print("PASS: disjoint patient lists and 200 distinct usable traces reproduced")


def check_unverified_database(directory):
    source = directory / "wrong.db"
    output = directory / "refused"
    source.write_bytes(b"not the published database")
    result = subprocess.run(
        [sys.executable, str(Path(__file__).with_name("respdb_tables.py")),
         "export", str(source), str(output)],
        capture_output=True, text=True,
    )
    assert result.returncode == 1 and "checksum differs" in result.stderr
    assert not output.exists()
    print("PASS: unverified database refused before export")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("database", nargs="?", type=Path)
    parser.add_argument("output", nargs="?", type=Path)
    args = parser.parse_args()
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(SplitTest)
    passed = unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful()
    with tempfile.TemporaryDirectory() as temp:
        check_unverified_database(Path(temp))
    if args.database and args.output:
        check_export(args.database, args.output)
    elif args.database or args.output:
        parser.error("database and output must be given together")
    sys.exit(0 if passed else 1)
