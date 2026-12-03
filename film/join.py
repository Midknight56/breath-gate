#!/usr/bin/env python3
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Join the five clips into one film that opens on the live therapist console.

Writes evidence/film/exhale-gate-film.mp4 and evidence/film/captions.srt (burned in), the only caption file.
An 8 s card of the saved record closes the film when the record exists.
"""
import argparse
import re
import subprocess
import tempfile
from pathlib import Path

from check import GATE_CAPTION
from gate_card import default_record, draw_card

ORDER = (
    ("02-console", "The therapist console, live: the breath, the window and the beam."),
    ("01-beam", "The beam fires only while the tumour is in the window."),
    ("03-hold", "A cough, a frozen sensor or a lost process holds the beam."),
    ("04-predict", "Prediction cuts beam time outside the window."),
    ("05-gate", GATE_CAPTION),
)
STYLE = ("FontName=DejaVu Sans,FontSize=11,PrimaryColour=&H00FFFFFF,OutlineColour=&H80000000,"
         "BorderStyle=3,Outline=1,Shadow=0,MarginV=3")


def seconds(path):
    out = subprocess.run(["ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "csv=p=0",
                          str(path)], check=True, capture_output=True, text=True).stdout
    return float(out)


def stamp(ms):
    s, f = divmod(int(round(ms)), 1000)
    m, s = divmod(s, 60)
    return f"00:{m:02d}:{s:02d},{f:03d}"


WORDS = {1: "One", 2: "Two", 3: "Three", 4: "Four", 5: "Five", 6: "Six", 7: "Seven", 8: "Eight", 9: "Nine", 10: "Ten"}


def record_caption(record):
    """Name the counted runs and their one commit, from the record's own table."""
    text = record.read_text(encoding="utf-8")
    verdict = re.search(r"^\*\*(\d+) of \1 counted runs passed every row\.\*\*$", text, re.M)
    commits = set(re.findall(r"^\| \d+ \| ([0-9a-f]{7}),", text, re.M))
    if verdict and len(commits) == 1 and int(verdict.group(1)) in WORDS:
        return f"{WORDS[int(verdict.group(1))]} counted runs at {commits.pop()}."
    return "The saved record: every whole gate run from a fresh copy."


def join(folder, record):
    start, rows, names = 0.0, [], []
    order = list(ORDER)
    if record is not None:
        card = folder / "06-gate-runs.png"
        draw_card(record, card)
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-loop", "1", "-framerate", "30", "-t", "8", "-i", str(card),
                        "-c:v", "libx264", "-pix_fmt", "yuv420p", "-r", "30", str(folder / "06-gate-runs.mp4")],
                       check=True)
        order.append(("06-gate-runs", record_caption(record)))
    for index, (stem, text) in enumerate(order, 1):
        clip = folder / f"{stem}.mp4"
        length = seconds(clip) * 1000
        rows.append(f"{index}\n{stamp(start)} --> {stamp(start + length)}\n{text}\n")
        start += length
        names.append(clip.resolve())
    srt = folder / "captions.srt"
    srt.write_text("\n".join(rows), encoding="utf-8", newline="\n")
    with tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False) as listing:
        for name in names:
            listing.write(f"file '{name}'\n")
    film = folder / "exhale-gate-film.mp4"
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "concat", "-safe", "0", "-i", listing.name,
                    "-vf", f"subtitles={srt}:force_style='{STYLE}'", "-an", "-c:v", "libx264",
                    "-preset", "medium", "-crf", "20", "-pix_fmt", "yuv420p", "-movflags", "+faststart",
                    str(film)], check=True)
    Path(listing.name).unlink()
    print(f"PASS Joined film: {film}, {seconds(film):.2f} s, opens on the live console, captions burned in")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", nargs="?", type=Path, default=Path("evidence/film"))
    parser.add_argument("--record", type=Path, help="whole gate record to use for the closing card")
    args = parser.parse_args()
    record = args.record
    if record is None and (fallback := default_record()).is_file():
        record = fallback
    join(args.folder, record)
