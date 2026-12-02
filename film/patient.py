# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Run the patient view recorder with the film's recorded steps."""

import argparse
import importlib.util
from pathlib import Path


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("work", type=Path)
    parser.add_argument("--engine", type=Path)
    args = parser.parse_args()
    launcher = Path(__file__).resolve().parents[1] / "sim/view3d/capture.py"
    spec = importlib.util.spec_from_file_location("patient_view", launcher)
    patient_view = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(patient_view)
    engine = args.engine or patient_view.GODOT
    if not engine.is_file():
        parser.error(f"Patient view executable not found: {engine}")
    patient_view.record(args.work.resolve(), engine.resolve(), 240)
