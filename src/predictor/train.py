"""Fit a predictor using only the training patients."""

import argparse
import csv
from dataclasses import dataclass
from pathlib import Path

import numpy as np


RATE = 25
HORIZON_STEPS = 12
HORIZON_MS = 1000 * HORIZON_STEPS // RATE
LEARN_STEPS = 20 * RATE
SEED = 20261202
HISTORIES = range(8, 33)
MODEL_VERSION = "BG_PREDICTOR_0.1"
LINEAR_MODEL_VERSION = "BG_PREDICTOR_0.2"
LAGS = 32
RIDGE = 1e-3


@dataclass(frozen=True)
class Signal:
    signal: int
    patient: str
    rate_hz: int
    samples: int
    path: Path


def table(path):
    with path.open(encoding="utf-8", newline="") as stream:
        yield from csv.DictReader(stream, delimiter="\t")


def load_split(folder):
    membership = {}
    for row in table(folder / "split.tsv"):
        patient, group = row["patient"], row["set"]
        if not patient or patient in membership or group not in {"train", "test"}:
            raise ValueError(f"invalid split membership for patient {patient}")
        membership[patient] = group
    split = {"train": [], "test": []}
    signal_ids = set()
    for row in table(folder / "signals.tsv"):
        patient, group = row["patient"], row["set"]
        signal = int(row["signal"])
        rate, count = int(row["rate_hz"]), int(row["samples"])
        if (membership.get(patient) != group or signal in signal_ids
                or rate not in {25, 66} or count < 2):
            raise ValueError(f"invalid manifest entry for signal {signal}")
        signal_ids.add(signal)
        split[group].append(Signal(signal, patient, rate, count, folder / row["path"]))
    if not all(split.values()):
        raise ValueError("both patient groups need signals")
    return split


def read_signal(trace):
    with trace.path.open(encoding="utf-8") as stream:
        header = [stream.readline().rstrip() for _ in range(4)]
        if header != [f"# patient={trace.patient}", f"# signal={trace.signal}",
                      f"# rate_hz={trace.rate_hz}", "# source=RespDB"]:
            raise ValueError(f"trace header differs from manifest: {trace.signal}")
        values = np.loadtxt(stream, ndmin=1)
    if values.shape != (trace.samples,) or not np.isfinite(values).all():
        raise ValueError(f"trace samples differ from manifest: {trace.signal}")
    if trace.rate_hz == RATE:
        return values
    # Replay uses the nominal rate in the exported header.
    resampled_count = (len(values) - 1) * RATE // trace.rate_hz + 1
    return np.interp(np.arange(resampled_count) * (trace.rate_hz / RATE),
                     np.arange(len(values)), values)


def lag_matrix(mm):
    """Rows of the last LAGS readings relative to the newest one."""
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


def fit_training_weights(training):
    signals = [read_signal(trace) for trace in training]
    eligible = [mm for mm in signals if len(mm) > LAGS + HORIZON_STEPS]
    return fit_linear(eligible), len(eligible)


def linear_forecast(mm, weights):
    out = np.full(len(mm), np.nan)
    out[LAGS - 1:] = mm[LAGS - 1:] + lag_matrix(mm) @ weights
    return out


def benchmark_inputs(values, signal):
    # Smooth only to create reference truth and the reproducible noisy benchmark input.
    spectrum = np.fft.rfft(values)
    spectrum[np.fft.rfftfreq(len(values), 1 / RATE) > 1] = 0
    truth = np.fft.irfft(spectrum, n=len(values))
    rng = np.random.default_rng([SEED, signal])
    noisy = truth + rng.normal(0, truth.std() / (10 ** (27 / 20)), len(truth))
    low, high = noisy[:LEARN_STEPS].min(), noisy[:LEARN_STEPS].max()
    if low == high:
        return noisy - low, truth - low
    scale = 2 / (high - low)
    return (noisy - low) * scale - 1, (truth - low) * scale - 1


def forecast(noisy, history):
    time = np.arange(1 - history, 1, dtype=float)
    centered = time - time.mean()
    weights = 1 / history + centered * (HORIZON_STEPS - time.mean()) / np.square(centered).sum()
    return np.convolve(noisy, weights[::-1], mode="valid")


def score(noisy, truth, history):
    origins = slice(LEARN_STEPS, -HORIZON_STEPS)
    estimates = forecast(noisy, history)[LEARN_STEPS - history + 1:-HORIZON_STEPS]
    target = truth[LEARN_STEPS + HORIZON_STEPS:]
    return (np.square(estimates - target).sum(),
            np.square(truth[origins] - target).sum())


def forecast_errors(values, signal, history):
    return score(*benchmark_inputs(values, signal), history)


def tune(traces):
    error = np.zeros(len(HISTORIES))
    forecast_count = signal_count = 0
    patients = set()
    for trace in traces:
        values = read_signal(trace)
        if len(values) <= LEARN_STEPS + HORIZON_STEPS:
            continue
        noisy, truth = benchmark_inputs(values, trace.signal)
        for i, history in enumerate(HISTORIES):
            error[i] += score(noisy, truth, history)[0]
        forecast_count += len(values) - LEARN_STEPS - HORIZON_STEPS
        signal_count += 1
        patients.add(trace.patient)
    if not forecast_count:
        raise ValueError("no eligible training forecasts")
    best = int(error.argmin())
    return HISTORIES[best], len(patients), signal_count, error[best] / forecast_count


def load_model(path):
    version, horizon, history = path.read_text(encoding="ascii").split()
    history = int(history)
    if version != MODEL_VERSION or int(horizon) != HORIZON_MS or history not in HISTORIES:
        raise ValueError("invalid predictor model")
    return history


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dataset", type=Path)
    parser.add_argument("model", type=Path)
    parser.add_argument("--linear", action="store_true", help="export the 32 lag model")
    args = parser.parse_args()
    try:
        training = load_split(args.dataset)["train"]
        if args.linear:
            weights, signals = fit_training_weights(training)
            if not np.isfinite(weights).all():
                raise ValueError("nonfinite linear model")
            coefficients = " ".join(format(weight, ".17g") for weight in weights)
            args.model.write_text(
                f"{LINEAR_MODEL_VERSION} {HORIZON_MS} linear {LAGS}\n{coefficients}\n",
                encoding="ascii",
            )
            print(f"Fit: {signals}/{len(training)} train signals, {LAGS} lags, {HORIZON_MS} ms.")
            return
        history, patients, signals, mse = tune(training)
        args.model.write_text(f"{MODEL_VERSION} {HORIZON_MS} {history}\n", encoding="ascii")
    except (OSError, ValueError, KeyError, np.linalg.LinAlgError) as error:
        parser.exit(1, f"{error}\n")
    print(f"Fit: {patients} train patients, {signals}/{len(training)} train signals, "
          f"history {history}, {HORIZON_MS} ms, scaled MSE {mse:.5f}.")


if __name__ == "__main__":
    main()
