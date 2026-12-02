# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Capture the live therapist page and a stopped sensor feed."""

import argparse
from pathlib import Path
import re
import subprocess
import time

from playwright.sync_api import Error, sync_playwright


SIZE = {"width": 1280, "height": 720}
SECONDS = 12
POLL_RATE = 5


def guest(name, command):
    return subprocess.check_output(
        ["bash", "-c", 'qvm ssh "$1" "$2"', "film", name, command],
        text=True, timeout=20,
    ).strip()


def prepare(page):
    page.add_style_tag(path=Path(__file__).with_name("console.css"))
    page.evaluate("""() => {
        const clean = element => {
            const text = element.textContent.replace(/samples?/gi, word =>
                (word[0] === 'S' ? 'Reading' : 'reading') + (word.endsWith('s') ? 's' : ''));
            if (text !== element.textContent) element.textContent = text;
        };
        document.querySelectorAll('dt').forEach(clean);
        for (const element of document.querySelectorAll('#reason, #breath-summary, #trace-summary')) {
            clean(element);
            new MutationObserver(() => clean(element)).observe(element, {
                childList: true, subtree: true, characterData: true,
            });
        }
    }""")
    footer = page.locator("footer").bounding_box()
    if footer["y"] + footer["height"] > SIZE["height"]:
        raise ValueError(f"The console ends at row {footer['y'] + footer['height']:.0f} "
                         f"of the {SIZE['height']} row capture")


def wait_until(deadline):
    time.sleep(max(0, deadline - time.monotonic()))


def read_status(page):
    return page.evaluate("""() => {
        const id = name => document.getElementById(name);
        return {
            lamp: id('lamp').dataset.state,
            reason: id('reason').textContent,
            count: Number(id('samples').textContent),
            curve: id('breath-line').getAttribute('d').includes('L'),
            band: Number(id('breath-band').getAttribute('height')),
        };
    }""")


def wait_for(page, predicate, message):
    deadline = time.monotonic() + 15
    while time.monotonic() < deadline:
        status = read_status(page)
        if predicate(status):
            return
        time.sleep(0.1)
    raise ValueError(f"{message}: {status['lamp']}, {status['reason']}, {status['count']} readings")


def record(page, folder, freeze=None):
    folder.mkdir()
    started = time.monotonic()
    frames = []
    for index in range(SECONDS * POLL_RATE):
        wait_until(started + index / POLL_RATE)
        # Drop a late shot instead of speeding up the page. The render uses the last shot in the gap.
        if index and time.monotonic() - started > (index + 1) / POLL_RATE:
            continue
        status = read_status(page)
        if freeze is not None and index >= 20:
            if not frames or frames[-1][1]["lamp"] != "on" or status["lamp"] != "on":
                raise ValueError("The beam must be on as the sensor feed stops")
            freeze()
            freeze = None
        page.screenshot(path=folder / f"{index:03d}.jpg", type="jpeg", quality=94, timeout=4000)
        frames.append((index, status))
    if len(frames) < SECONDS * POLL_RATE * 0.85:
        raise ValueError(f"{folder.name}: the browser missed too many recording frames")
    return frames


def capture(url, name, work, executable):
    with sync_playwright() as playwright:
        browser = playwright.chromium.launch(headless=True, executable_path=executable)
        try:
            page = browser.new_page(viewport=SIZE, device_scale_factor=1)
            page.goto(url, wait_until="load")
            wait_for(page, lambda item: item["lamp"] == "off", "Console did not report the initial hold")
            prepare(page)
            pid = guest(name, "/tmp/tracker-in --trace /tmp/console-trace.txt "
                        "</dev/null >/tmp/film-tracker.log 2>&1 & echo $!")
            if not re.fullmatch(r"[1-9][0-9]*", pid):
                raise ValueError("Could not read the sensor replay process ID")

            wait_for(page, lambda item: item["count"] >= 620, "The live curve did not fill")
            normal = record(page, work / "02-console")
            if {status["lamp"] for _, status in normal} != {"off", "on"}:
                raise ValueError("The breathing curve must show the beam switching both ways")
            still = next((index for index, item in normal if
                          index >= 15 and item["lamp"] == "on" and item["curve"] and item["band"] > 0), None)
            if still is None:
                raise ValueError("No console still showed the beam on over the developed curve")
            (work / "console-still.txt").write_text(str(still), encoding="ascii")
            wait_for(page, lambda item: item["count"] >= 1782 and item["lamp"] == "on",
                     "The beam did not open on the steady input")
            hold = record(page, work / "03-hold", lambda: guest(name, "kill -STOP " + pid))
            steady = [(index, item) for index, item in hold if index >= 25]
            if not steady or any(item["lamp"] != "off" or item["reason"] != "Stale reading"
                                 for _, item in steady):
                raise ValueError("The stopped sensor did not keep the beam off with the expected reason")
            if len({item["count"] for _, item in steady}) != 1:
                raise ValueError("The displayed reading count moved after the sensor stopped")
            print("PASS Live console showed both beam states. The sensor stopped, the lamp went off, "
                  "and the reading count held.", flush=True)
        finally:
            browser.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("url")
    parser.add_argument("name")
    parser.add_argument("work", type=Path)
    parser.add_argument("--browser", type=Path)
    args = parser.parse_args()
    try:
        capture(args.url, args.name, args.work, args.browser)
    except (OSError, ValueError, Error, subprocess.SubprocessError) as error:
        parser.exit(1, f"FAIL live capture: {error}\n")
