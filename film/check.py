# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Check the numbered film clips, captions, stills and capture survey."""

import argparse
import csv
from decimal import Decimal
from hashlib import sha256
import json
import math
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


OUTPUT = Path(__file__).resolve().parents[1] / "evidence/film"
CLIPS = ("01-beam", "02-console", "03-hold", "04-predict", "05-gate")
GATE_CAPTION = "A recorded gate run from a fresh copy."
CAPTIONS = (
    "The beam fires only while the tumour is in the window.",
    "The therapist sees the breath, the window and the beam.",
    "A cough, a frozen sensor or a lost process holds the beam.",
    "Prediction cuts beam time outside the window.",
    GATE_CAPTION,
)
STILLS = ("01-beam", "02-console", "05-gate")
PATIENT_FRAMES = 240
TERMINAL_SECONDS = 5
BANNED = re.compile(
    r"\b(?:simulat(?:e[ds]?|ing|ions?)|tests?|fakes?|samples?|demos?|mocks?|sandbox(?:es)?"
    r"|qemu|qnxqemu|godot|varian|rpm|chromium|playwright|ubuntu|wsl|elekta|accuray|viewray"
    r"|siemens|hitachi|mevion|iba|ion beam applications)\b", re.I,
)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def run(*args):
    return subprocess.check_output([str(arg) for arg in args], timeout=120)


def probe(path):
    return json.loads(run("ffprobe", "-v", "error", "-show_streams", "-of", "json", path))["streams"]


def timecode(milliseconds):
    seconds, fraction = divmod(milliseconds, 1000)
    minutes, second = divmod(seconds, 60)
    hours, minute = divmod(minutes, 60)
    return f"{hours:02d}:{minute:02d}:{second:02d},{fraction:03d}"


def captions(durations):
    start = Decimal(0)
    blocks = []
    for index, (duration, text) in enumerate(zip(durations, CAPTIONS), 1):
        end = start + duration
        times = f"{timecode(round(start * 1000))} --> {timecode(round(end * 1000))}"
        blocks.append(f"{index}\n{times}\n{text}")
        start = end
    return "\n\n".join(blocks) + "\n"


def survey(path):
    with path.open(encoding="utf-8", newline="") as stream:
        rows = list(csv.DictReader(stream))
    require(len(rows) >= 5, "too few window observations")
    previous = 0.0
    count = 0
    for row in rows:
        now = float(row["seconds"])
        require(math.isfinite(now) and 0 <= now - previous <= 0.35,
                "window survey has a gap or goes backwards")
        require(row["user_desktop_windows"] == "0", "capture reached the owner's desktop")
        previous = now
        if row["handle"]:
            left, top, right, bottom = (int(row[key]) for key in ("left", "top", "right", "bottom"))
            require(left < right and top < bottom, "invalid window bounds")
            require(right < -2048 or left > 2048, "capture entered the protected x range")
            require(row["intersects_monitor"] == "0", "capture touched a monitor")
            count += 1
    require(count >= 3, "too few sightings of the off screen window")
    print(f"PASS {len(rows)} window observations. All {count} visible windows were off screen.")


def words(image):
    result = subprocess.run(
        ["tesseract", str(image), "stdout", "-l", "eng", "--psm", "11"],
        env={**os.environ, "OMP_THREAD_LIMIT": "1"}, check=True,
        capture_output=True, text=True, timeout=30,
    )
    return " ".join(result.stdout.split())


def check_live_beam(output):
    proof = json.loads((output / "live-beam.json").read_text(encoding="utf-8"))
    require(proof["source"] == "/state" and proof["frames"] == PATIENT_FRAMES
            and proof["fresh_frames"] == PATIENT_FRAMES,
            "the patient view needs one fresh guest reading for every frame")
    require(0 < proof["beam_on_frames"] < PATIENT_FRAMES
            and 0 < proof["outside_frames"] < PATIENT_FRAMES
            and proof["beam_on_outside_frames"] == 0,
            "the patient view needs both beam states and no beam on outside the window")
    require(proof["clip_sha256"] == sha256((output / "01-beam.mp4").read_bytes()).hexdigest(),
            "the live beam receipt does not match the clip")
    # The reader sometimes joins the two words ("BEAMON") when a light badge sits behind them.
    require(re.search(r"\bBEAM\s*ON\b", words(output / "01-beam.png"), re.I),
            "the patient still must show the beam on")
    print("PASS One fresh guest reading per patient frame. The beam never shows on outside the window.")


def check_words(output, info):
    lines = []
    matches = []
    terminal = False

    def read(label, image):
        visible = words(image)
        lines.append(f"{label} | {visible}")
        matches.extend(f"{label}: {match.group()}" for match in BANNED.finditer(visible))
        return visible

    with tempfile.TemporaryDirectory(prefix="breath-film-check-") as temporary:
        work = Path(temporary)
        for name, (duration, fps) in zip(CLIPS, info):
            frames = work / name
            frames.mkdir()
            run("ffmpeg", "-v", "error", "-threads", 2, "-i", output / f"{name}.mp4",
                "-vf", rf"select=not(mod(n\,{2 * fps}))", "-fps_mode", "vfr", "-threads", 1,
                frames / "%03d.png")
            images = sorted(frames.glob("*.png"))
            times = range(0, math.ceil(duration), 2)
            require(len(images) == len(times), f"{name}: missing frames for word check")
            for second, image in zip(times, images):
                visible = read(f"{name} at {second:02d} s", image)
                if name == "05-gate" and second < TERMINAL_SECONDS:
                    terminal |= bool(re.search(r"\bQNX\s+\$\s+uname\s+-sr\b", visible, re.I)
                                     and re.search(r"\bQNX\s+8\.0\.0\b", visible))
        for name in STILLS:
            read(f"{name}.png", output / f"{name}.png")
    result = f"{len(matches)} hits in {len(lines)} images."
    (output / "word-check.txt").write_text("\n".join([result, *matches, "", *lines]) + "\n",
                                           encoding="utf-8")
    require(not matches, result + " " + ", ".join(matches))
    print(f"PASS Word check. {result}")
    require(terminal, "the final clip must show the guest prompt and uname output")
    print("PASS The final clip shows the guest terminal.")


def check(output):
    expected = [*(f"{clip}.mp4" for clip in CLIPS), *(f"{still}.png" for still in STILLS),
                "window-survey.csv", "live-beam.json"]
    missing = [name for name in expected if not (output / name).is_file()]
    require(not missing, "missing " + ", ".join(missing))
    info = []
    for clip in CLIPS:
        path = output / f"{clip}.mp4"
        streams = probe(path)
        require(len(streams) == 1, f"{path.name}: expected one stream and no sound")
        video = streams[0]
        require((video["codec_type"], video["codec_name"]) == ("video", "h264"),
                f"{path.name}: expected H.264 video")
        require((video["width"], video["height"]) in ((1280, 720), (1920, 1080)),
                f"{path.name}: unexpected picture size")
        rate = video["avg_frame_rate"]
        require(rate in ("25/1", "30/1") and video["r_frame_rate"] == rate,
                f"{path.name}: expected 25 or 30 frames per second")
        fps = int(rate.split("/")[0])
        frames = int(video["nb_frames"])
        duration = Decimal(frames) / fps
        require(abs(duration - Decimal(video["duration"])) < Decimal("0.000002"),
                f"{path.name}: playback time does not match frame count")
        require(10 <= duration <= 40, f"{path.name}: expected 10 to 40 seconds")
        info.append((duration, fps))
        print(f"PASS {path.name}. {duration:.2f} s. {path.stat().st_size:,} bytes.")
    durations = [duration for duration, _ in info]
    require(sum(durations) < 180, "total runs 3:00 or longer")
    live = sum(durations[:3])
    if (output / "predict-live.json").is_file():
        live += durations[3]
    require(live > sum(durations) / 2,
            "live footage must be most of the film")
    joined = output / "captions.srt"
    if joined.is_file():
        text = joined.read_text(encoding="utf-8")
        blocks = text.strip().split("\n\n")
        require(text.startswith("1\n00:00:00,000 --> ") and "The therapist console, live" in blocks[0],
                "the film's captions must open on the live therapist console")
        require(len(blocks) >= 5 and not re.search(r"\blive\b", blocks[4], re.I),
                "the gate replay caption must avoid calling the recording live")
        print("PASS One caption file, for the joined film, opening on the live console.")
    for still in STILLS:
        image, = probe(output / f"{still}.png")
        require(image["codec_name"] == "png" and (image["width"], image["height"]) in
                ((1280, 720), (1920, 1080)), f"{still}.png: unexpected image format")
    survey(output / "window-survey.csv")
    check_live_beam(output)
    check_words(output, info)
    print(f"PASS Five silent clips and three stills. Total {sum(durations):.2f} s.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=OUTPUT)
    args = parser.parse_args()
    try:
        check(args.output)
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
        sys.exit(f"FAIL film: {error}")
