#!/usr/bin/env python3
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Join the five clips into one film that opens on the live therapist console.

Writes evidence/film/exhale-gate-film.mp4 and evidence/film/captions.srt (burned in), the only caption file.
If evidence/gate-10-runs.md exists, an 8 s card of that saved record closes the film.
Usage: python3 film/join.py [evidence/film]
"""
import subprocess
import sys
import tempfile
from pathlib import Path

ORDER = (
    ("02-console", "The therapist console, live: the breath, the window and the beam."),
    ("01-beam", "The beam fires only while the tumour is in the window."),
    ("03-hold", "A cough, a frozen sensor or a lost process holds the beam."),
    ("04-predict", "Prediction cuts beam time outside the window."),
    ("05-gate", "Every check passes on a fresh start."),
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


def main():
    folder = Path(sys.argv[1] if len(sys.argv) > 1 else "evidence/film")
    start, rows, names = 0.0, [], []
    order = list(ORDER)
    record = Path("evidence/gate-10-runs.md")
    if record.exists():
        card = folder / "06-gate-runs.png"
        subprocess.run(["python3", "-B", "film/gate_card.py", str(record), str(card)], check=True)
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-loop", "1", "-framerate", "30", "-t", "8", "-i", str(card),
                        "-c:v", "libx264", "-pix_fmt", "yuv420p", "-r", "30", str(folder / "06-gate-runs.mp4")],
                       check=True)
        order.append(("06-gate-runs", "The saved record: every whole gate run from a fresh copy."))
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
    main()
