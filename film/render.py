# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Render the two results cards and encode the five film clips."""

import argparse
from decimal import Decimal
from hashlib import sha256
import json
from pathlib import Path
import re
import shutil

from PIL import Image, ImageDraw, ImageFont

from check import BANNED, CLIPS, TERMINAL_SECONDS, run
import look


ROOT = Path(__file__).resolve().parents[1]
SIZE = (look.px(1280), look.px(720))
FONTS = Path("/usr/share/fonts/truetype/dejavu")
WHITE = look.TEXT
SOFT = look.SOFT
BLUE = look.ACCENT_INK
GREEN = look.ACCENT_INK
LINE = look.LINE
FPS = 30
CARD_SECONDS = 10


def card(section, title, title_size=53):
    image = Image.new("RGB", SIZE, look.PAGE)
    draw = look.Scaled(ImageDraw.Draw(image))

    def text(x, y, label, size, colour=WHITE, bold=False):
        face = "DejaVuSans-Bold.ttf" if bold else "DejaVuSans.ttf"
        draw.text((x, y), label, font=ImageFont.truetype(str(FONTS / face), look.px(size)),
                  fill=colour, anchor="lt")

    draw.ellipse((64, 58, 80, 74), fill=look.ACCENT)
    text(92, 55, "EXHALE GATE  /  " + section, 22, SOFT, True)
    text(60, 104, title, title_size, bold=True)
    draw.line((64, 190, 1216, 190), fill=LINE, width=2)
    return image, draw, text


def prediction(path):
    receipt = (ROOT / "tests/target/t6-equal-after.txt").read_text(encoding="utf-8")
    cohort = re.search(r"(\d+) of \d+ test traces, (\d+) patients", receipt)
    result = re.search(r"held inside time at ([\d.]+) s and changed outside time from "
                       r"([\d.]+) s to ([\d.]+) s", receipt)
    if cohort is None or result is None:
        raise ValueError("Missing equal inside time result")
    traces, patients = map(int, cohort.groups())
    _, before, after = map(Decimal, result.groups())
    if (traces, patients, round(before), round(after)) != (1147, 251, 17507, 12097):
        raise ValueError("Prediction evidence differs from the film brief")

    image, draw, text = card("PREDICTION", "Less beam time outside the window")
    text(64, 228, "Same beam time inside the window", 31, SOFT)
    for x, label, value, hue in ((64, "Without prediction", before, look.GREY_BAR),
                                 (656, "With prediction", after, look.ACCENT)):
        draw.rounded_rectangle((x, 306, x + 560, 535), radius=16, fill=look.PANEL, outline=LINE, width=2)
        text(x + 30, 339, label, 28, SOFT)
        text(x + 27, 395, f"{value:,.0f} s", 73, SOFT if x == 64 else BLUE, True)
        draw.rounded_rectangle((x + 31, 493, x + 529, 507), radius=7, fill=look.WASH)
        draw.rounded_rectangle((x + 31, 493, x + 31 + 498 * float(value / before), 507),
                               radius=7, fill=hue)
    text(64, 593, f"{traces:,} recorded breathing traces from {patients} patients", 30, SOFT)
    image.save(path)


GATE_PLAY_SECONDS = 8
ROW = re.compile(r"^\| (S0|T\d+) \| ([^|]+) \| (PASS|FAIL|SKIP) \|")


def gate_lines(raw):
    """Keep the progress lines, the rows without the log column, and the summary."""
    text = re.sub(r"\x1b\[[0-9;?]*[A-Za-z]", "", raw.decode("utf-8", errors="replace"))
    shown = []
    for line in text.replace("\r\n", "\n").split("\n"):
        line = line.rsplit("\r", 1)[-1]
        row = ROW.match(line)
        if line.startswith("Running "):
            shown.append(line)
        elif row:
            shown.append(f"{row.group(1):<3} {row.group(3)}  {row.group(2).strip()}")
        elif re.match(r"^\d+ failed and \d+ skipped out of \d+ rows\.$", line):
            shown.append(line)
    return shown


def gate_frames(work, folder, start):
    """Replay the terminal of the real gate run recorded during the film build."""
    log = (work / "gate.log").read_bytes().split(b"\n", 1)[1]
    events = []
    clock = Decimal(0)
    end = 0
    for row in (work / "gate.time").read_text(encoding="ascii").splitlines():
        delta, length = row.split()
        clock += Decimal(delta)
        end += int(length)
        events.append((clock, end))
    final = gate_lines(log[:end])
    summary = re.fullmatch(r"0 failed and 0 skipped out of (\d+) rows\.", final[-1]) if final else None
    rows = [line for line in final if re.match(r"^(S0|T\d+) ", line)]
    if summary is None or len(rows) != int(summary.group(1)) or any(" PASS " not in line for line in rows):
        raise ValueError("The recorded gate run did not pass every row")
    total = events[-1][0]
    mono = ImageFont.truetype(str(FONTS / "DejaVuSansMono.ttf"), look.px(19))
    measured, frame = None, folder / "gate.png"
    for index in range(CARD_SECONDS * FPS):
        moment = min(total, Decimal(index) / FPS * total / GATE_PLAY_SECONDS)
        upto = max([size for when, size in events if when <= moment], default=0)
        if upto != measured:
            image, draw, _ = card("FRESH START",
                                  f"Every check, recorded: {total:.0f} s shown in {GATE_PLAY_SECONDS} s",
                                  title_size=43)
            draw.rounded_rectangle((64, 228, 1216, 680), radius=16, fill=look.TERMINAL, outline=LINE, width=2)
            lines = ["$ bash scripts/gate.sh", *gate_lines(log[:upto])][-17:]
            for number, line in enumerate(lines):
                hue = look.TERMINAL_GREEN if line.startswith("0 failed") or " PASS " in line else look.TERMINAL_TEXT
                draw.text((92, 246 + number * 25), line[:96], font=mono, fill=hue)
            frame.unlink(missing_ok=True)
            image.save(frame)
            measured = upto
        (folder / f"{start + index:03d}.png").hardlink_to(frame)


def terminal_frames(work):
    # Classic script logs give one elapsed delta and byte count per write.
    # Drop the recorder's header and footer. Only replay shell output bytes.
    terminal = (work / "terminal.log").read_bytes().split(b"\n", 1)[1]
    events = []
    clock = Decimal(0)
    end = 0
    for row in (work / "terminal.time").read_text(encoding="ascii").splitlines():
        delta, length = row.split()
        clock += Decimal(delta)
        end += int(length)
        events.append((clock, end))
    visible = terminal[:end].decode("ascii")
    if (not events or events[-1][0] >= TERMINAL_SECONDS - 2
            or not re.search(r"^QNX \$ uname -sr\r?\nQNX 8\.0\.0\r?$", visible, re.M)
            or BANNED.search(visible) or re.search(r"[^\x20-\x7e\r\n]", visible)):
        raise ValueError("The guest terminal recording is incomplete or cannot be shown")

    folder = work / "final-frames"
    folder.mkdir()
    event = 0
    measured = -1
    frame = folder / "terminal.png"
    terminal_count = TERMINAL_SECONDS * FPS
    for index in range(terminal_count):
        second = Decimal(index) / FPS
        while event < len(events) and events[event][0] <= second:
            event += 1
        if event != measured:
            image, draw, _ = card("RECORDED GUEST", "System shell")
            draw.rounded_rectangle((64, 228, 1216, 652), radius=16, fill=look.TERMINAL, outline=LINE, width=2)
            output = terminal[:events[event - 1][1]].decode("ascii") if event else ""
            draw.multiline_text((96, 274), "\n".join(output.splitlines()), fill=look.TERMINAL_TEXT,
                                font=ImageFont.truetype(str(FONTS / "DejaVuSansMono.ttf"), look.px(32)), spacing=14)
            frame.unlink(missing_ok=True)
            image.save(frame)
            measured = event
        (folder / f"{index:03d}.png").hardlink_to(frame)
    gate_frames(work, folder, terminal_count)
    return folder


def encode(path, seconds, *input_options):
    run("ffmpeg", "-v", "error", "-y", *input_options, "-t", seconds,
        "-vf", "scale=1920:1080:flags=lanczos,fps=30", "-an", "-c:v", "libx264",
        "-preset", "medium", "-crf", 19, "-threads", 3, "-pix_fmt", "yuv420p",
        "-movflags", "+faststart", path)


def encode_console(folder, path):
    # Hold the last shot on a missed capture tick while keeping wall clock time.
    last = folder / "000.jpg"
    for index in range(60):
        image = folder / f"{index:03d}.jpg"
        if image.is_file():
            last = image
        else:
            shutil.copyfile(last, image)
    encode(path, 12, "-framerate", 5, "-i", folder / "%03d.jpg")


def still(clip, second, path):
    run("ffmpeg", "-v", "error", "-y", "-ss", second, "-threads", 2, "-i", clip,
        "-frames:v", 1, "-threads", 1, path)


def render(work, patient, output):
    output.mkdir()
    beam, console, hold, predict, final = (output / f"{name}.mp4" for name in CLIPS)
    encode(beam, 10, "-threads", 2, "-i", patient / "patient.avi")
    still(beam, "0.167", output / "01-beam.png")
    shutil.copyfile(patient / "windows.csv", output / "window-survey.csv")
    encode_console(work / "02-console", console)
    encode_console(work / "03-hold", hold)
    console_index = int((work / "console-still.txt").read_text(encoding="ascii"))
    still(console, Decimal(console_index) / 5 + Decimal("0.034"), output / "02-console.png")
    proof = json.loads((work / "live-beam.json").read_text(encoding="ascii"))
    proof["clip_sha256"] = sha256(beam.read_bytes()).hexdigest()
    (output / "live-beam.json").write_text(json.dumps(proof, indent=2) + "\n", encoding="ascii")
    prediction_card = work / "prediction.png"
    prediction(prediction_card)
    encode(predict, CARD_SECONDS, "-loop", 1, "-framerate", FPS, "-i", prediction_card)
    terminal = terminal_frames(work)
    final_seconds = TERMINAL_SECONDS + CARD_SECONDS
    encode(final, final_seconds, "-framerate", FPS, "-i", terminal / "%03d.png")
    still(final, Decimal(final_seconds) - Decimal("0.5"), output / "05-gate.png")
    durations = map(Decimal, (10, 12, 12, CARD_SECONDS, final_seconds))
    list(durations)  # The joined film writes the only caption file (film/join.py).


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("work", type=Path)
    parser.add_argument("patient", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    render(args.work, args.patient, args.output)
