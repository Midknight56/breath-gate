#!/usr/bin/env python3
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Join the five clips into one film that opens on the live therapist console.

Writes evidence/film/exhale-gate-film.mp4 and evidence/film/film-captions.srt (burned in).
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
    for index, (stem, text) in enumerate(ORDER, 1):
        clip = folder / f"{stem}.mp4"
        length = seconds(clip) * 1000
        rows.append(f"{index}\n{stamp(start)} --> {stamp(start + length)}\n{text}\n")
        start += length
        names.append(clip.resolve())
    srt = folder / "film-captions.srt"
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
