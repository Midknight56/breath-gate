# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Take one real picture of the live therapist page, with the beam on over a developed curve."""

import argparse
from pathlib import Path
import time

from playwright.sync_api import sync_playwright

from capture import SIZE, read_status, wait_for


def main(url, name, output, scale, executable, start):
    with sync_playwright() as playwright:
        browser = playwright.chromium.launch(headless=True, executable_path=executable)
        try:
            page = browser.new_page(viewport=SIZE, device_scale_factor=scale)
            page.goto(url, wait_until="load")
            wait_for(page, lambda item: item["lamp"] == "off", "Console did not report the initial hold")
            start()
            fill = time.monotonic() + 45
            while read_status(page)["count"] < 1700:
                if time.monotonic() > fill:
                    raise ValueError("The live curve did not fill")
                time.sleep(0.2)
            deadline = time.monotonic() + 20
            while time.monotonic() < deadline:
                status = read_status(page)
                if status["lamp"] == "on" and status["curve"] and status["band"] > 0:
                    time.sleep(0.3)
                    if read_status(page)["lamp"] == "on":
                        page.screenshot(path=output, type="png")
                        print(f"PASS Still of the live console: {output}", flush=True)
                        return
                time.sleep(0.05)
            raise ValueError("The beam was never on over the developed curve")
        finally:
            browser.close()


if __name__ == "__main__":
    import subprocess
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("url")
    parser.add_argument("name")
    parser.add_argument("output", type=Path)
    parser.add_argument("--scale", type=float, default=1.5)
    parser.add_argument("--browser", type=Path)

    def start_tracker():
        subprocess.check_output(
            ["bash", "-c", 'qvm ssh "$1" "$2"', "film", args.name,
             "/tmp/tracker-in --trace /tmp/console-trace.txt </dev/null >/tmp/film-tracker.log 2>&1 &"],
            text=True, timeout=20)

    args = parser.parse_args()
    main(args.url, args.name, args.output, args.scale, args.browser, start_tracker)
