"""Compare the shipped straight line predictor with a trained linear model, host only.

This is a research check, not part of the gate. It replays the same held out traces
as T6 with a plain gate rule (beam on when the sample and the forecast are both in
the window, delivered 480 ms later), first with the straight line forecast, then with
a direct 12 step linear model fitted by least squares on the training patients only.
Both arms are then matched to the no prediction inside time by widening the window,
as in T6, and the outside time is compared.

Usage: python tools/predictor_compare.py <full export> <history>
"""

import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src" / "predictor"))
from train import HORIZON_STEPS, LEARN_STEPS, load_split, read_signal  # noqa: E402

STEP_S = 0.04
LAGS = 32          # samples of history given to the trained model
RIDGE = 1e-3


def line_forecast(mm, history):
    """Straight line through the last `history` samples, extended 12 steps (as predictor.c)."""
    time = np.arange(1 - history, 1, dtype=float)
    centered = time - time.mean()
    weights = 1 / history + centered * (HORIZON_STEPS - time.mean()) / np.square(centered).sum()
    out = np.full(len(mm), np.nan)
    out[history - 1:] = np.convolve(mm, weights[::-1], mode="valid")
    return out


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


def replay(mm, forecast, low, high, padding):
    """Return (inside steps, outside steps, threshold list) for one trace."""
    n = len(mm)
    i = np.arange(LEARN_STEPS, n - HORIZON_STEPS)
    arrive = mm[i + HORIZON_STEPS]
    tumour_in = (arrive >= low) & (arrive <= high)
    if forecast is None:
        allow = (mm[i] >= low - padding) & (mm[i] <= high + padding)
        need = None
    else:
        f = forecast[i]
        ok = np.isfinite(f)
        lesser, greater = np.minimum(mm[i], f), np.maximum(mm[i], f)
        need = np.maximum(0, np.maximum(low - lesser, greater - high))
        need[~ok] = np.inf
        allow = need <= padding
    return int((allow & tumour_in).sum()), int((allow & ~tumour_in).sum()), (need, tumour_in)


def matched_padding(needs, target):
    """Smallest window widening that gives at least `target` inside steps."""
    inside = np.sort(np.concatenate([n[t] for n, t in needs]))
    inside = inside[np.isfinite(inside)]
    if target > len(inside):
        raise ValueError("cannot match the baseline inside time")
    return float(inside[target - 1])


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    split = load_split(Path(sys.argv[1]))
    history = int(sys.argv[2])
    train = [read_signal(t) for t in split["train"]]
    weights = fit_linear([mm for mm in train if len(mm) > LAGS + HORIZON_STEPS])

    tests = []
    for trace in split["test"]:
        mm = read_signal(trace)
        if len(mm) <= LEARN_STEPS + HORIZON_STEPS:
            continue
        low, high = np.quantile(mm[:LEARN_STEPS], [0.05, 0.45])
        if low != high:
            tests.append((trace, mm, low, high))

    base_in = base_out = 0
    arms = {"straight line": [], "trained linear": []}
    for trace, mm, low, high in tests:
        a, b, _ = replay(mm, None, low, high, 0)
        base_in, base_out = base_in + a, base_out + b
        arms["straight line"].append((mm, line_forecast(mm, history), low, high))
        arms["trained linear"].append((mm, linear_forecast(mm, weights), low, high))

    print(f"{len(tests)} held out traces, {len({t.patient for t, *_ in tests})} patients, "
          f"480 ms delay, straight line history {history}, trained model {LAGS} lags "
          f"fitted on {len(train)} training traces.")
    print(f"No prediction: inside {base_in * STEP_S:,.2f} s, outside {base_out * STEP_S:,.2f} s, "
          f"outside share {100 * base_out / (base_in + base_out):.2f} %.")
    per_trace = {}
    for name, runs in arms.items():
        rmse = []
        for mm, f, *_ in runs:
            idx = np.arange(LEARN_STEPS, len(mm) - HORIZON_STEPS)
            rmse.append(np.sqrt(np.mean((f[idx] - mm[idx + HORIZON_STEPS]) ** 2)))
        same = [replay(mm, f, lo, hi, 0)[:2] for mm, f, lo, hi in runs]
        needs = [replay(mm, f, lo, hi, 0)[2] for mm, f, lo, hi in runs]
        pad = matched_padding(needs, base_in)
        matched = [replay(mm, f, lo, hi, pad)[:2] for mm, f, lo, hi in runs]
        per_trace[name] = matched
        s_in, s_out = (sum(x) for x in zip(*same))
        m_in, m_out = (sum(x) for x in zip(*matched))
        print(f"{name}: median forecast error {np.median(rmse):.3f} mm. "
              f"Same window: inside {s_in * STEP_S:,.2f} s, outside {s_out * STEP_S:,.2f} s. "
              f"Matched inside {m_in * STEP_S:,.2f} s (window +{pad:.3f} mm each edge): "
              f"outside {m_out * STEP_S:,.2f} s, outside share {100 * m_out / (m_in + m_out):.2f} %.")

    line, linear = per_trace["straight line"], per_trace["trained linear"]
    gain = [(l[1] - t[1], k) for k, (l, t) in enumerate(zip(line, linear))]
    best, k = max(gain)
    trace = tests[k][0]
    print(f"Largest single trace change: signal {trace.signal} (patient {trace.patient}), "
          f"outside time {line[k][1] * STEP_S:.2f} s with the straight line, "
          f"{linear[k][1] * STEP_S:.2f} s with the trained model, at matched inside time.")
    print(f"Traces where the trained model had less outside time: "
          f"{sum(g > 0 for g, _ in gain)} of {len(gain)}; more: {sum(g < 0 for g, _ in gain)}.")


if __name__ == "__main__":
    main()
