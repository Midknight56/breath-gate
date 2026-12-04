#!/usr/bin/env python3
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Draw the saved whole gate record as a 1280 by 720 film card."""

import argparse
import re
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

import look

ROOT = Path(__file__).resolve().parents[1]
FONTS = Path("/usr/share/fonts/truetype/dejavu")
LINK = re.compile(r"\[([^\]]+)\]\((?:[^()]|\([^()]*\))*\)")
XS = tuple(look.px(x) for x in (48, 128, 332, 518, 1232))


def default_record():
    current = ROOT / "evidence/gate-13-runs.md"
    return current if current.is_file() else ROOT / "evidence/gate-10-runs.md"


def font(size, bold=False):
    face = "DejaVuSans-Bold.ttf" if bold else "DejaVuSans.ttf"
    return ImageFont.truetype(str(FONTS / face), look.px(size))


def record_table(source):
    text = source.read_text(encoding="utf-8")
    verdict = re.search(r"^\*\*(\d+ of \d+ counted runs[^*\n]*)\*\*$", text, re.M)
    headings, rows = None, []
    for line in text.splitlines():
        if not line.lstrip().startswith("|"):
            if headings is not None:
                break
            continue
        cells = [c.strip().replace(r"\|", "|")
                 for c in re.split(r"(?<!\\)\|", LINK.sub(r"\1", line).strip().strip("|"))]
        if len(cells) != 5:
            continue
        if cells[0] == "Run" and cells[3] == "Rows passed":
            headings = (cells[0], *cells[2:])
        elif headings is not None and cells[0].isdigit():
            rows.append((cells[0], *cells[2:]))
    if not rows:
        raise ValueError(f"No run table in {source}")
    summary = verdict[1] if verdict else f"{len(rows)} runs in the saved record."
    return summary, headings, rows


def wrap(text, width, face):
    lines = []
    line = ""
    for word in text.split():
        candidate = f"{line} {word}" if line else word
        if line and face.getlength(candidate) > width:
            lines.append(line)
            line = word
        else:
            line = candidate
        while face.getlength(line) > width:
            cut = len(line) - 1
            while face.getlength(line[:cut]) > width:
                cut -= 1
            lines.append(line[:cut])
            line = line[cut:]
    if line:
        lines.append(line)
    return lines


def row_layout(cells, face):
    return [wrap(cell, right - left - 12, face)
            for cell, left, right in zip(cells, XS, XS[1:])]


def draw_card(source, target):
    verdict, headings, rows = record_table(source)
    image = Image.new("RGB", (look.px(1280), look.px(720)), look.PAGE)
    draw = ImageDraw.Draw(image)
    draw.text((look.px(48), look.px(36)), "Whole gate, fresh copies, saved record", font=font(34, True), fill=look.TEXT)
    draw.text((look.px(48), look.px(88)), verdict, font=font(26, True), fill=look.ACCENT_INK)

    for size in range(18, 11, -1):
        face, bold = font(size), font(size, True)
        line_height = sum(face.getmetrics())
        header = row_layout(headings, bold)
        layout = []
        for run, machines, passed, t9 in rows:
            notes = []
            if "not counted" in passed.lower():
                detail = f"{passed[0].upper() + passed[1:]}. {t9[:1].upper() + t9[1:]}"
                notes = wrap(detail.replace("qvm: ", ""), XS[-1] - XS[0] - look.px(20), face)
                passed, t9 = "Not counted", ""
            layout.append((row_layout((run, machines, passed, t9), face), notes))
        used = max(map(len, header)) * line_height + look.px(10)
        used += sum((max(map(len, cells)) + len(notes)) * line_height + look.px(8) for cells, notes in layout)
        if used <= look.px(490):
            break
    else:
        raise ValueError(f"Run table is too long to fit a readable card: {source}")

    def write(lines, x, y, face, colour):
        for index, line in enumerate(lines):
            draw.text((x, y + index * line_height), line, font=face, fill=colour)

    y = look.px(145)
    for x, lines in zip(XS, header):
        write(lines, x, y, bold, look.SOFT)
    y += max(map(len, header)) * line_height + look.px(10)
    for cells, notes in layout:
        draw.line((XS[0], y - look.px(3), XS[-1], y - look.px(3)), fill=look.LINE, width=look.px(1))
        for x, lines in zip(XS, cells):
            write(lines, x, y, face, look.SOFT if notes else look.TEXT)
        y += max(map(len, cells)) * line_height
        write(notes, XS[0] + look.px(16), y, face, look.SOFT)
        y += len(notes) * line_height + look.px(8)

    draw.text((look.px(48), look.px(659)), "Our own program on a QEMU test machine, on a shared PC, not a measure of QNX.",
              font=font(17), fill=look.SOFT)
    image.save(target)
    print(f"PASS Gate card: {len(rows)} runs, {verdict}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("record", nargs="?", type=Path, default=default_record())
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    draw_card(args.record, args.output)
