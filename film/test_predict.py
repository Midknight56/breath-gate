# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Replay the live film trace with the two models and without prediction."""

from pathlib import Path
import subprocess
import sys

import numpy as np

from predict import SECONDS, clip_steps, read_trace

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src" / "predictor"))
from train import RATE, linear_forecast


def replay(work, trace):
    models = [work / arm / "predictor.model" for arm in ("baseline", "trained")]
    result = subprocess.check_output([work / "replay", trace, *models], text=True)
    return np.loadtxt(result.splitlines())


def score(rate, readings, decisions):
    start_samples, delay = clip_steps(rate)
    start = start_samples - 1
    end = start + SECONDS * rate
    outside = np.abs(readings[start + delay:end + delay]) > 3
    on = decisions[start:end, :3].astype(bool)
    outside_s = (on & outside[:, None]).sum(axis=0) / rate
    inside_s = (on & ~outside[:, None]).sum(axis=0) / rate
    for arm, inside, outside in zip(("Off", "Straight line", "Trained"), inside_s, outside_s):
        print(f"{rate:2d} per second  {arm:13s}  {inside:.2f} s inside  {outside:.2f} s outside"
              f"  {(inside + outside) / SECONDS:.2%} duty")
    return inside_s, outside_s


def check(work):
    trained = work / "trained" / "predictor.model"
    weights = np.loadtxt(trained, skiprows=1)
    baseline_trace = work / "baseline" / "console-trace.txt"
    trained_trace = work / "trained" / "console-trace.txt"
    base_rate, base_readings = read_trace(baseline_trace)
    trained_rate, trained_readings = read_trace(trained_trace)
    assert base_rate == 66 and trained_rate == RATE == 25
    assert clip_steps(base_rate) == (300, 32)
    assert clip_steps(trained_rate) == (114, 12)
    assert len(base_readings) / base_rate == len(trained_readings) / trained_rate == 64
    np.testing.assert_allclose(
        trained_readings, np.interp(np.arange(len(trained_readings)) * (base_rate / trained_rate),
                                    np.arange(len(base_readings)), base_readings),
        atol=1e-7, rtol=0,
    )

    for trace, rate, readings in ((baseline_trace, base_rate, base_readings),
                                  (trained_trace, trained_rate, trained_readings)):
        decisions = replay(work, trace)
        expected = linear_forecast(np.asarray(readings), weights)
        np.testing.assert_allclose(decisions[:, 4], expected, atol=1e-11, rtol=0)
        assert np.isfinite(decisions[7:, 3]).all() and np.isnan(decisions[:7, 3]).all()
        inside, outside = score(rate, np.asarray(readings), decisions)
        if rate == base_rate:
            assert outside[2] == outside[0] > 2 and outside[1] < 0.25
        else:
            assert inside[2] > 1 and outside[2] < outside[1] < 0.25 < outside[0]

    # A common shift and scale must carry through the forecast with the same units.
    input_rows = baseline_trace.read_text(encoding="ascii").splitlines()
    shifted = work / "shifted.txt"
    np.savetxt(shifted, 2 * np.asarray(base_readings) + 5,
               header="\n".join(input_rows[:4]), comments="")
    original = replay(work, baseline_trace)[:, 3:]
    np.testing.assert_allclose(replay(work, shifted)[:, 3:], 2 * original + 5, atol=1e-11, rtol=0)
    print("PASS model format, history order, units, seconds per trace and current sample checks")


if __name__ == "__main__":
    check(Path(sys.argv[1]))
