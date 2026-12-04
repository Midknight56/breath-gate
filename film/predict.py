# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Capture clip 04 live: the same breath on two fresh guests, prediction off and on.

Both guests run the real beam, controller and console. The guest marked "on" also runs the
predictor and its controller requires a current prediction. Both trackers replay the same
trace and start together. The clip stacks both live therapist pages. Beside each page it
shows the console's own beam duty and the beam time outside the window during the clip,
counted from the live controller state: a beam on reading counts as outside when the
trace position 480 ms later (when the beam arrives) is outside the window.
"""

import os
import argparse
import json
import math
from pathlib import Path
import re
import subprocess
import threading
import time
import urllib.request


SIZE = {"width": 1280, "height": 720}
SECONDS = 10
POLL_RATE = 5
STATE_RATE = 25
DELAY_S = 0.480
WARMUP_S = 300 / 66
CROP = (28, 66, 1252, 407)   # the chart panel of the therapist page, in page pixels
PAGE_SIZE = (1017, 283)   # on the 1280 by 720 plan
FONTS = Path("/usr/share/fonts/truetype/dejavu")
ARMS = ("off", "on")


def font(size, bold=False):
    from PIL import ImageFont
    import look
    return ImageFont.truetype(str(FONTS / ("DejaVuSans-Bold.ttf" if bold else "DejaVuSans.ttf")), look.px(size))


def guest(name, command):
    return subprocess.check_output(["bash", "-c", 'qvm ssh "$1" "$2"', "film", name, command],
                                   text=True, timeout=20).strip()


def read_trace(path):
    rows = path.read_text(encoding="ascii").splitlines()
    if len(rows) < 5 or not rows[2].startswith("# rate_hz="):
        raise ValueError("Missing film trace rate or readings")
    rate = int(rows[2].removeprefix("# rate_hz="))
    if rate <= 0:
        raise ValueError("Film trace rate must be positive")
    return rate, [float(row) for row in rows[4:]]


def clip_steps(rate):
    return math.ceil(WARMUP_S * rate), round(DELAY_S * rate)


class Counter(threading.Thread):
    """Poll one console's state and count beam time that arrives outside the window."""

    def __init__(self, url, trace, delay_samples):
        super().__init__(daemon=True)
        self.url, self.trace = url, trace
        self.delay_samples = delay_samples
        self.outside_s = 0.0
        self.counting = False
        self.stop = False
        self.state = None
        self.error = None

    def run(self):
        last = None
        try:
            while not self.stop:
                with urllib.request.urlopen(self.url + "/state", timeout=2) as response:
                    state = json.load(response)["state"]
                now = time.monotonic()
                if state is not None:
                    if self.counting and last is not None and last[1]["beamOn"]:
                        index = int(last[1]["samples"]) - 1 + self.delay_samples
                        low, high = last[1]["lowMm"], last[1]["highMm"]
                        if 0 <= index < len(self.trace) and not low <= self.trace[index] <= high:
                            self.outside_s += now - last[0]
                    last = (now, state)
                    self.state = state
                time.sleep(1 / STATE_RATE)
        except (OSError, ValueError, KeyError) as error:
            self.error = error


def compose(shots, labels, path):
    from PIL import Image, ImageDraw
    import look
    px = look.px
    image = Image.new("RGB", (px(1280), px(720)), look.PAGE)
    draw = look.Scaled(ImageDraw.Draw(image))
    draw.line((16, 360, 1264, 360), fill=look.LINE, width=2)
    for row, (shot, (title, colour, duty, outside)) in enumerate(zip(shots, labels)):
        top = 14 + row * 353
        # The shots are page pixels at 1.5 times, so the crop box scales with them.
        page = Image.open(shot).crop(tuple(px(v) for v in CROP)).resize(
            (px(PAGE_SIZE[0]), px(PAGE_SIZE[1])), Image.LANCZOS)
        image.paste(page, (px(16), px(top + 12 + (327 - PAGE_SIZE[1]) // 2)))
        size = 26
        while size > 14 and draw.draw.textlength(title, font=font(size, True)) > px(1280 - 1048 - 12):
            size -= 1
        draw.text((1048, top + 24), title, font=font(size, True), fill=colour)
        draw.text((1048, top + 96), "Beam duty", font=font(20), fill=look.SOFT)
        draw.text((1048, top + 122), duty, font=font(34, True), fill=look.TEXT)
        draw.text((1048, top + 188), "Beam outside", font=font(20), fill=look.SOFT)
        draw.text((1048, top + 212), "the window", font=font(20), fill=look.SOFT)
        draw.text((1048, top + 240), f"{outside:.1f} s", font=font(34, True), fill=colour)
    image.save(path)


def capture(urls, names, trace_path, work, output, executable):
    from playwright.sync_api import sync_playwright
    rate, trace = read_trace(trace_path)
    start_samples, delay_samples = clip_steps(rate)
    frames = work / "04-predict"
    frames.mkdir()
    counters = {arm: Counter(urls[arm], trace, delay_samples) for arm in ARMS}
    with sync_playwright() as playwright:
        browser = playwright.chromium.launch(headless=True, executable_path=executable)
        try:
            pages = {}
            for arm in ARMS:
                pages[arm] = browser.new_page(viewport=SIZE, device_scale_factor=1.5)
                pages[arm].goto(urls[arm], wait_until="load")
            for counter in counters.values():
                counter.start()
            starts = [threading.Thread(target=guest, args=(names[arm],
                      "/tmp/tracker-in --trace /tmp/console-trace.txt"
                      + (" --predictor" if arm == "on" else "")
                      + " </dev/null >/tmp/film-tracker.log 2>&1 &")) for arm in ARMS]
            for thread in starts:
                thread.start()
            for thread in starts:
                thread.join()
            deadline = time.monotonic() + 30
            while time.monotonic() < deadline:
                states = [counters[arm].state for arm in ARMS]
                if all(s and int(s["samples"]) >= start_samples for s in states):
                    break
                time.sleep(0.1)
            else:
                raise ValueError("The two live trackers did not both start")
            for counter in counters.values():
                counter.counting = True
            started = time.monotonic()
            labels = []
            for index in range(SECONDS * POLL_RATE):
                time.sleep(max(0, started + index / POLL_RATE - time.monotonic()))
                shots = []
                for arm in ARMS:
                    shot = frames / f"{arm}-{index:03d}.jpg"
                    pages[arm].screenshot(path=shot, type="jpeg", quality=94, timeout=4000)
                    shots.append(shot)
                row = []
                for arm, title, colour in (("off", "Prediction off", "#12302b"),
                                           ("on", "Trained model on" if os.environ.get("BG_LIVE_MODEL") == "trained" else "Prediction on", "#0b6552")):
                    duty = pages[arm].locator("#duty").text_content()
                    row.append((title, colour, duty, counters[arm].outside_s))
                labels.append([[str(shot) for shot in shots], row])
        finally:
            for counter in counters.values():
                counter.stop = True
            browser.close()
    for counter in counters.values():
        if counter.error:
            raise ValueError(f"state poll failed: {counter.error}")
    off, on = labels[-1][1][0][3], labels[-1][1][1][3]
    if not on < off:
        raise ValueError(f"prediction did not cut outside time in the clip: {off:.2f} s to {on:.2f} s")
    (frames / "labels.json").write_text(json.dumps(labels), encoding="ascii")
    proof = {"seconds": SECONDS, "rate_hz": rate, "delay_samples": delay_samples,
             "outside_s": {"off": round(off, 2), "on": round(on, 2)},
             "duty": {"off": labels[-1][1][0][2], "on": labels[-1][1][1][2]},
             "samples": {arm: int(counters[arm].state["samples"]) for arm in ARMS}}
    (output.parent / "predict-live.json").write_text(json.dumps(proof, indent=2) + "\n", encoding="ascii")
    print(f"PASS Live prediction capture: outside {off:.2f} s off, {on:.2f} s on; "
          f"duty {proof['duty']['off']} off, {proof['duty']['on']} on.", flush=True)


def compose_all(work, output):
    """Second step, run with system Python (Pillow and the shared encoder)."""
    from render import encode
    frames = work / "04-predict"
    labels = json.loads((frames / "labels.json").read_text(encoding="ascii"))
    for index, (shots, row) in enumerate(labels):
        compose([Path(shot) for shot in shots], row, frames / f"{index:03d}.png")
    encode(output, SECONDS, "-framerate", POLL_RATE, "-i", frames / "%03d.png")
    print(f"PASS Live prediction clip: {len(labels)} frames composed.", flush=True)


if __name__ == "__main__":
    import sys
    if sys.argv[1:2] == ["--compose"]:
        compose_all(Path(sys.argv[2]), Path(sys.argv[3]))
        sys.exit(0)
    from playwright.sync_api import Error
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("url_off")
    parser.add_argument("url_on")
    parser.add_argument("name_off")
    parser.add_argument("name_on")
    parser.add_argument("trace", type=Path)
    parser.add_argument("work", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--browser", type=Path)
    args = parser.parse_args()
    try:
        capture({"off": args.url_off, "on": args.url_on}, {"off": args.name_off, "on": args.name_on},
                args.trace, args.work, args.output, args.browser)
    except (OSError, ValueError, Error, subprocess.SubprocessError) as error:
        parser.exit(1, f"FAIL live prediction capture: {error}\n")
