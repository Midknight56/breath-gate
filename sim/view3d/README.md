# Patient view for the film

Run this from the project root. Use a fresh folder under `sim/view3d/build/` for each run.

```powershell
python sim/view3d/test_render.py sim/view3d/build/film
```

The check builds the demo from the existing patient model in Ubuntu. It records ten seconds at 24 frames per second. The clip is `patient.avi`. The folder also holds the model steps, window positions and capture log.

The picture starts at one pixel on a private Windows desktop. The launcher never switches to it. The picture expands only after the window moves clear of the screens. Sound is muted. The window list counts startup windows on the private desktop and records the bounds of each full size window. It also checks for capture windows on the user's desktop at every sample.

Each frame takes one recorded model step. The demo uses seed 123 and reads the beam cue through the model callback. The cue uses a narrow chest band for the film. The dose counters come from the patient model. This is a research prototype, not a medical device.

To use another run, pass its exported steps. Supply one row per frame at 24 steps per second. Each row carries the observed beam state and the model state at the end of that step. Keep the header shown in `film_steps.c`.

```powershell
python sim/view3d/capture.py sim/view3d/build/replay --steps path/to/steps.csv
```

The first failure is in [render-before.txt](render-before.txt). The passing check is in [render-after.txt](render-after.txt). The window list is in [render-windows.csv](render-windows.csv).
