"""Replay every held out signal at its native cadence on the host controller."""

import argparse
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "src" / "predictor"))
from train import load_split


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dataset", type=Path)
    parser.add_argument("runner", type=Path)
    args = parser.parse_args()

    traces = load_split(args.dataset)["test"]
    counts = {25: 0, 66: 0}
    samples = inside = open_inside = open_outside = 0
    for trace in traces:
        command = [args.runner, trace.path, str(trace.signal), trace.patient,
                   str(trace.rate_hz), str(trace.samples)]
        checked, in_band, on_inside, on_outside = map(int, subprocess.check_output(command).split())
        counts[trace.rate_hz] += 1
        samples += checked
        inside += in_band
        open_inside += on_inside
        open_outside += on_outside
    print(f"Full host replay: {sum(counts.values())} held out traces, "
          f"{counts[25]} at 25 samples per second, {counts[66]} at 66, {samples} samples.")
    print(f"Full host replay: {open_inside} of {inside} in window steps opened. "
          f"{open_outside} steps opened outside the window.")
    return int(not open_inside or open_outside != 0 or len(traces) <= 1000 or not all(counts.values()))


if __name__ == "__main__":
    sys.exit(main())
