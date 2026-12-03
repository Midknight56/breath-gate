#!/usr/bin/env python3
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Draw the saved whole gate record (evidence/gate-10-runs.md) as a 1280x720 card for the film.

Usage: python3 film/gate_card.py evidence/gate-10-runs.md evidence/film/06-gate-runs.png
"""
import re
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

FONTS = Path("/usr/share/fonts/truetype/dejavu")


def font(size, bold=False):
    return ImageFont.truetype(str(FONTS / ("DejaVuSans-Bold.ttf" if bold else "DejaVuSans.ttf")), size)


def main():
    source, target = Path(sys.argv[1]), Path(sys.argv[2])
    text = source.read_text(encoding="utf-8")
    verdict = re.search(r"\*\*(\d+ of \d+ counted runs passed every row\.)\*\*", text).group(1)
    rows = []
    for line in text.splitlines():
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if len(cells) == 5 and re.fullmatch(r"\d+", cells[0]):
            rows.append(cells)
    image = Image.new("RGB", (1280, 720), "#0c1723")
    draw = ImageDraw.Draw(image)
    draw.text((48, 36), "Whole gate, fresh copies, saved record", font=font(34, True), fill="#e6f4f8")
    draw.text((48, 88), verdict, font=font(26, True), fill="#70dbf4")
    head = ("Run", "QNX machines up", "Rows passed", "T9 permits closed within 91 ms")
    xs = (48, 140, 360, 560)
    y = 150
    for x, label in zip(xs, head):
        draw.text((x, y), label, font=font(19, True), fill="#a8c5d4")
    y += 34
    step = min(40, (630 - y) // max(1, len(rows)))
    for run, _started, machines, passed, t9 in rows:
        counted = "not counted" not in passed
        colour = "#e6f4f8" if counted else "#7f95a3"
        why = "machine limit reached, not counted" if "limit" in passed else "stopped from outside, not counted"
        cells = (run, machines, passed if counted else why,
                 t9.replace("; second build", "  |  second build"))
        for x, cell in zip(xs, cells):
            draw.text((x, y), cell, font=font(18), fill=colour)
        y += step
    draw.text((48, 636), "Our own program under QEMU on a shared PC, not a measure of QNX.", font=font(17),
              fill="#a8c5d4")
    image.save(target)
    print(f"PASS Gate card: {len(rows)} rows, {verdict}")


if __name__ == "__main__":
    main()
