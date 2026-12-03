#!/usr/bin/env python3
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Beam time outside the window per 10 minutes inside, from tests/target/t6-equal-after.txt.

Usage: python3 tools/beam_minutes.py > evidence/beam-minutes.txt
"""
import re
from pathlib import Path

SOURCE = Path("tests/target/t6-equal-after.txt")
line = next(l for l in SOURCE.read_text(encoding="utf-8").splitlines() if "held inside time at" in l)
inside, before, after = (float(x) for x in re.search(
    r"held inside time at ([\d.]+) s and changed outside time from ([\d.]+) s to ([\d.]+) s", line).groups())
print(f"Source: {SOURCE.as_posix()}, line: {line}")
print()
print(f"Without prediction: {before:.2f} s outside / {inside:.2f} s inside x 10 min = {before / inside * 10:.4f} min, "
      f"rounded {before / inside * 10:.1f} min outside per 10 min inside")
print(f"With prediction, same inside time: {after:.2f} s outside / {inside:.2f} s inside x 10 min = "
      f"{after / inside * 10:.4f} min, rounded {after / inside * 10:.1f} min outside per 10 min inside")
print("Host replay of saved breathing traces; research prototype, not a medical device.")
