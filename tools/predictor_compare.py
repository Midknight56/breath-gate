"""Compare the shipped straight line predictor with a trained linear model, host only.

Replay the T6 gate checks, window and beam delay with two forecasts.
Fit the trained model on training patients only. Widen each decision window
to match the T6 inside time while keeping the scoring window fixed.
"""

import argparse
import shlex
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tests" / "target"))
from equal_duty import (STEP_NS, beam_steps, check_fixed_reference, in_window,
                        matching_padding, planning_window, replay_inputs)
from train import HORIZON_STEPS, LEARN_STEPS, load_model, load_split, read_signal

STEP_S = STEP_NS / 1e9
LAGS = 32          # samples of history given to the trained model
RIDGE = 1e-3


def lag_matrix(mm):
    """Rows: the last LAGS samples relative to the newest one, for every step with full history."""
    rows = np.lib.stride_tricks.sliding_window_view(mm, LAGS)
    return rows - rows[:, -1:]


def fit_linear(traces):
    xtx = np.zeros((LAGS, LAGS))
    xty = np.zeros(LAGS)
    for mm in traces:
        x = lag_matrix(mm)[:-HORIZON_STEPS]
        y = mm[LAGS - 1 + HORIZON_STEPS:] - mm[LAGS - 1:-HORIZON_STEPS]
        xtx += x.T @ x
        xty += x.T @ y
    return np.linalg.solve(xtx + RIDGE * np.trace(xtx) / LAGS * np.eye(LAGS), xty)


def linear_forecast(mm, weights):
    out = np.full(len(mm), np.nan)
    out[LAGS - 1:] = mm[LAGS - 1:] + lag_matrix(mm) @ weights
    return out


def thresholds(measured, forecast, low, high):
    lower = low - np.minimum(measured, forecast)
    upper = np.maximum(measured, forecast) - high
    return np.maximum(0, np.maximum(lower, upper))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dataset", type=Path)
    parser.add_argument("model", type=Path)
    parser.add_argument("runner", type=Path)
    args = parser.parse_args()
    split = load_split(args.dataset)
    history = load_model(args.model)
    train = [read_signal(t) for t in split["train"]]
    weights = fit_linear([mm for mm in train if len(mm) > LAGS + HORIZON_STEPS])

    tests = []
    base_in = base_out = 0
    arms = {"straight line": [], "trained linear": []}
    for trace in split["test"]:
        mm = read_signal(trace)
        if len(mm) <= LEARN_STEPS + HORIZON_STEPS:
            continue
        low, high = planning_window(mm)
        if low == high:
            continue
        tests.append(trace)
        measured, eligible, line = replay_inputs(args.runner, history, mm, low, high)
        arrive = mm[LEARN_STEPS + HORIZON_STEPS:]
        inside = in_window(arrive, low, high)
        a, b = beam_steps(eligible & in_window(measured, low, high), inside)
        base_in, base_out = base_in + a, base_out + b
        linear = linear_forecast(mm, weights)[LEARN_STEPS:-HORIZON_STEPS]
        for runs, forecast in zip(arms.values(), (line, linear)):
            rms = np.sqrt(np.mean((forecast - arrive) ** 2))
            need = thresholds(measured, forecast, low, high)
            need[~eligible] = np.inf
            runs.append((need, inside, rms))

    print(f"$ python -B {shlex.join(['tools/predictor_compare.py', *sys.argv[1:]])}")
    print(f"Data: RespDB full export. {len(tests)} held out traces, "
          f"{len({t.patient for t in tests})} patients, "
          f"480 ms delay, straight line history {history}, trained model {LAGS} lags "
          f"fitted on {len(train)} training traces.")
    print("T6 gate checks and window: 5th to 45th percentile of the first 20 s. "
          "Zero tumour lag.")
    print(f"No prediction: inside {base_in * STEP_S:,.2f} s, outside {base_out * STEP_S:,.2f} s, "
          f"outside share {100 * base_out / (base_in + base_out):.2f} %.")
    per_trace = {}
    for name, runs in arms.items():
        candidates = np.concatenate([need[inside & np.isfinite(need)] for need, inside, _ in runs])
        pad = matching_padding(candidates, base_in)
        same = [beam_steps(need == 0, inside) for need, inside, _ in runs]
        matched = [beam_steps(need <= pad, inside) for need, inside, _ in runs]
        per_trace[name] = matched
        s_in, s_out = (sum(x) for x in zip(*same))
        m_in, m_out = (sum(x) for x in zip(*matched))
        if name == "straight line":
            check_fixed_reference((base_in, base_out), (s_in, s_out))
        if m_in != base_in:
            raise ValueError(f"{name} matched {m_in} of {base_in} inside steps")
        rmse = [rms for _, _, rms in runs]
        print(f"{name}: median forecast error {np.median(rmse):.3f} mm. "
              f"Same window: inside {s_in * STEP_S:,.2f} s, outside {s_out * STEP_S:,.2f} s. "
              f"Matched inside {m_in * STEP_S:,.2f} s (window +{pad:.3f} mm each edge): "
              f"outside {m_out * STEP_S:,.2f} s, outside share {100 * m_out / (m_in + m_out):.2f} %.")

    line, linear = per_trace["straight line"], per_trace["trained linear"]
    gain = [(l[1] - t[1], k) for k, (l, t) in enumerate(zip(line, linear))]
    _, k = max(gain)
    trace = tests[k]
    print(f"Largest single trace change: signal {trace.signal} (patient {trace.patient}), "
          f"outside time {line[k][1] * STEP_S:.2f} s with the straight line, "
          f"{linear[k][1] * STEP_S:.2f} s with the trained model, at matched inside time.")
    print(f"Traces where the trained model had less outside time: "
          f"{sum(g > 0 for g, _ in gain)} of {len(gain)}; more: {sum(g < 0 for g, _ in gain)}.")


if __name__ == "__main__":
    main()
