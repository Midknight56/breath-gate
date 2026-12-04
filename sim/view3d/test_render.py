"""Check the recorded patient view and its window placement."""

import argparse
import csv
import json
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
WIDTH, HEIGHT = 960, 540
FRAME_COUNT = 240
FRAME_BYTES = WIDTH * HEIGHT * 3
STEP_NS = 41_666_667


def require(condition, message):
    if not condition:
        raise ValueError(message)


def run_capture(run_dir):
    launcher = HERE / "capture.py"
    require(launcher.is_file(), "capture.py is missing")
    subprocess.run([sys.executable, str(launcher), str(run_dir)], check=True)


def read_steps(run_dir):
    with (run_dir / "steps.csv").open(encoding="utf-8", newline="") as stream:
        steps = list(csv.DictReader(stream))
    require(len(steps) == FRAME_COUNT, f"expected {FRAME_COUNT} model steps")
    chest = [float(step["chest_mm"]) for step in steps]
    inside = 0
    for index, step in enumerate(steps):
        require(int(step["step"]) == index + 1, f"step order at frame {index}")
        require(int(step["time_ns"]) == (index + 1) * STEP_NS, f"step time at frame {index}")
        position = float(step["tumour_mm"])
        expected = chest[index - 2] * 0.8 if index >= 2 else 0.0
        require(abs(position - expected) < 1e-9, f"tumour lag at frame {index}")
        low, high = float(step["target_low_mm"]), float(step["target_high_mm"])
        require((low, high) == (-0.75, 0.75), f"target changed at frame {index}")
        require(step["beam_on"] in {"0", "1"}, f"invalid beam state at frame {index}")
        if int(step["beam_on"]):
            require(low <= position <= high, f"beam outside target at frame {index}")
            inside += STEP_NS
        require(int(step["dose_inside_ns"]) == inside, f"inside dose at frame {index}")
        require(int(step["dose_outside_ns"]) == 0, f"outside dose at frame {index}")
    require(0 < inside < FRAME_COUNT * STEP_NS, "expected both beam states")
    return steps


def read_windows(run_dir):
    with (run_dir / "windows.csv").open(encoding="utf-8", newline="") as stream:
        samples = list(csv.DictReader(stream))
    require(len(samples) >= 5, "too few window samples")
    require(float(samples[0]["seconds"]) < 0.2, "first window sample started late")
    require(all(sample["user_desktop_windows"] == "0" for sample in samples),
            "capture touched the user's desktop")
    require(
        all(float(b["seconds"]) - float(a["seconds"]) < 0.4 for a, b in zip(samples, samples[1:])),
        "window sampling has a gap",
    )
    windows = [sample for sample in samples if sample["handle"]]
    require(len(windows) >= 3, "too few observations of the capture window")
    for window in windows:
        left, right = int(window["left"]), int(window["right"])
        require(right < -2048 or left > 2048, f"capture window crossed the screen: {window}")
        require(int(window["intersects_monitor"]) == 0, f"capture window touched a monitor: {window}")
    require(
        any(int(window["right"]) - int(window["left"]) >= WIDTH for window in windows),
        "the full size capture window was never observed",
    )
    return len(samples), len(windows)


def inspect_frame(frame):
    # Sample every other pixel in the cutaway, away from the text and legend.
    chest = []
    tumour = []
    target = []
    beam = []
    for y in range(120, 424, 2):
        offset = (y * WIDTH + 50) * 3
        for x in range(50, 630, 2):
            r, g, b = frame[offset:offset + 3]
            offset += 6
            if r < 45 and g < 80 and b < 75:                      # tumour: dark ink
                tumour.append(y)
            elif r < 60 and 130 < g < 185 and 100 < b < 160:      # target window: clinic green
                target.append((x, y))
            elif r > 200 and 140 < g < 195 and b < 75:            # beam core: amber
                beam.append(x)
            elif 85 <= r <= 215 and g - r >= 28 and abs(b - g) <= 22:  # chest: soft teal
                chest.append(y)
    return chest, tumour, target, beam


def verify_clip(run_dir, steps):
    movie = run_dir / "patient.avi"
    require(movie.is_file() and movie.stat().st_size > 0, "movie is missing or empty")
    info = json.loads(subprocess.check_output([
        "ffprobe", "-v", "error", "-show_streams", "-of", "json", str(movie),
    ]))
    video, = [stream for stream in info["streams"] if stream["codec_type"] == "video"]
    require((video["width"], video["height"]) == (WIDTH, HEIGHT), "unexpected frame size")
    require(video["r_frame_rate"] == "24/1", "unexpected frame rate")
    if any(stream["codec_type"] == "audio" for stream in info["streams"]):
        sound = subprocess.check_output([
            "ffmpeg", "-v", "error", "-i", str(movie), "-map", "0:a", "-f", "s16le", "-",
        ])
        require(not any(sound), "movie contains audible samples")

    chest_tops = []
    tumour_centres = []
    target_positions = set()
    rendered_on = 0
    with subprocess.Popen([
        "ffmpeg", "-v", "error", "-threads", "1", "-i", str(movie),
        "-an", "-pix_fmt", "rgb24", "-threads", "1", "-f", "rawvideo", "-",
    ], stdout=subprocess.PIPE) as decoder:
        try:
            for index, step in enumerate(steps):
                frame = decoder.stdout.read(FRAME_BYTES)
                require(len(frame) == FRAME_BYTES, f"incomplete frame {index}")
                chest, tumour, target, beam = inspect_frame(frame)
                require(len(chest) >= 500, f"chest missing in frame {index}")
                require(len(tumour) >= 28, f"tumour missing in frame {index}")
                require(len(target) >= 25, f"target missing in frame {index}")
                beam_on = len(beam) >= 65
                require(beam_on == bool(int(step["beam_on"])), f"beam mismatch in frame {index}")
                rendered_on += beam_on
                chest_tops.append(min(chest))
                tumour_centres.append(sum(tumour) / len(tumour))
                target_positions.add((
                    min(x for x, y in target), max(x for x, y in target),
                    min(y for x, y in target), max(y for x, y in target),
                ))
            require(not decoder.stdout.read(1), "movie has extra frames")
        except BaseException:
            if decoder.poll() is None:
                decoder.kill()
            raise
        finally:
            decoder.stdout.close()
            code = decoder.wait()
        require(code == 0, "movie decode did not finish")
    require(len(set(chest_tops)) >= 4, "chest did not visibly breathe")
    require(len(target_positions) == 1, "target moved in the view")
    require(max(tumour_centres) - min(tumour_centres) >= 25, "tumour barely moved")
    _, _, target_top, target_bottom = next(iter(target_positions))
    require(30 <= target_bottom - target_top <= 45, "the target band has the wrong height")
    require(
        all(target_top < y < target_bottom for y, step in zip(tumour_centres, steps)
            if step["beam_on"] == "1"),
        "the rendered beam turned on with the tumour outside the rendered target",
    )
    for key, positions, tolerance in (
        ("tumour_mm", tumour_centres, 2.0),
        ("chest_mm", chest_tops, 4.0),
    ):
        values = [float(step[key]) for step in steps]
        low = values.index(min(values))
        high = values.index(max(values))
        slope = (positions[high] - positions[low]) / (values[high] - values[low])
        require(slope < 0, f"{key} moved in the wrong direction")
        require(
            all(abs(pixel - (positions[low] + slope * (value - values[low]))) <= tolerance
                for pixel, value in zip(positions, values)),
            f"visible {key} did not track the recorded model",
        )
    return rendered_on


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("run_dir", type=Path)
    parser.add_argument("--check-existing", action="store_true")
    args = parser.parse_args()
    try:
        if not args.check_existing:
            run_capture(args.run_dir)
        steps = read_steps(args.run_dir)
        samples, windows = read_windows(args.run_dir)
        on = verify_clip(args.run_dir, steps)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(f"FAIL: {error}", file=sys.stderr)
        return 1
    print(f"PASS: {FRAME_COUNT} frames matched the model. Beam on in {on}, off in {FRAME_COUNT - on}.")
    print("PASS: chest, tumour and target visible. Silent clip.")
    print(f"PASS: {samples} window surveys. All {windows} observations were off screen.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
