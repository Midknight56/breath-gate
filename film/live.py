# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Read the live controller through the console and prepare the patient frames."""

import argparse
import csv
from dataclasses import dataclass
import json
import math
from pathlib import Path
import time
from urllib.request import urlopen

from check import PATIENT_FRAMES


FPS = 24
SOURCE = "/state"
STEP_NS = 1_000_000_000


@dataclass(frozen=True)
class Reading:
    capture_ns: int
    mm: float
    low_mm: float
    high_mm: float
    beam_on: bool

    @property
    def outside(self):
        return not self.low_mm <= self.mm <= self.high_mm


def read_state(url):
    with urlopen(url + SOURCE, timeout=1) as response:
        state = json.load(response)["state"]
    if state is None:
        raise ValueError("The console did not report controller state")
    reading = Reading(int(state["lastCaptureNs"]), state["lastSampleMm"],
                      state["lowMm"], state["highMm"], state["beamOn"])
    if (type(reading.beam_on) is not bool or reading.capture_ns < 0
            or not all(math.isfinite(value) for value in (reading.mm, reading.low_mm, reading.high_mm))
            or reading.low_mm >= reading.high_mm):
        raise ValueError("The console reported an invalid patient frame")
    if reading.beam_on and reading.outside:
        raise ValueError("The recorded lamp was on outside the reported window")
    return reading


def capture(url):
    # At most 21 seconds, all within the recorded part of the tracker input.
    # A missed tick breaks the candidate cut so the film never skips a beat.
    frames = []
    started = time.monotonic()
    for index in range(21 * FPS):
        deadline = started + index / FPS
        time.sleep(max(0, deadline - time.monotonic()))
        reading = read_state(url)
        timely = time.monotonic() < deadline + 1 / FPS
        if (not timely or not reading.capture_ns
                or (frames and reading.capture_ns <= frames[-1].capture_ns)):
            frames.clear()
            continue
        frames.append(reading)
        if len(frames) < PATIENT_FRAMES:
            continue
        cut = frames[-PATIENT_FRAMES:]
        on = sum(frame.beam_on for frame in cut)
        outside = sum(frame.outside for frame in cut)
        if all(frame.beam_on for frame in cut[:6]) and 24 <= on and 24 <= outside:
            return cut
    raise ValueError("No full patient shot had fresh readings and clear beam changes")


def save(frames, patient, proof):
    with (patient / "steps.csv").open("w", encoding="ascii", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow("step,time_ns,chest_mm,tumour_mm,target_low_mm,target_high_mm,"
                        "beam_on,dose_inside_ns,dose_outside_ns".split(","))
        dose_inside = dose_outside = 0
        for step, frame in enumerate(frames, 1):
            # The display shows the gated chest reading as its tumour position.
            # These counters count displayed frames, not physical dose.
            frame_ns = step * STEP_NS // FPS
            increment = frame_ns - (step - 1) * STEP_NS // FPS
            if frame.beam_on and frame.outside:
                dose_outside += increment
            if frame.beam_on and not frame.outside:
                dose_inside += increment
            capture_ns = frame.capture_ns - frames[0].capture_ns
            writer.writerow((step, capture_ns, frame.mm, frame.mm, frame.low_mm, frame.high_mm,
                             int(frame.beam_on), dose_inside, dose_outside))
    proof.write_text(json.dumps({
        "source": SOURCE,
        "frames": len(frames),
        "fresh_frames": len({frame.capture_ns for frame in frames}),
        "beam_on_frames": sum(frame.beam_on for frame in frames),
        "outside_frames": sum(frame.outside for frame in frames),
        "beam_on_outside_frames": sum(frame.beam_on and frame.outside for frame in frames),
    }, indent=2) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("url")
    parser.add_argument("patient", type=Path)
    parser.add_argument("proof", type=Path)
    args = parser.parse_args()
    try:
        save(capture(args.url), args.patient, args.proof)
    except (KeyError, OSError, ValueError) as error:
        parser.exit(1, f"FAIL patient capture: {error}\n")
