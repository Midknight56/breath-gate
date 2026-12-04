# Exhale Gate film

Run from the project root in PowerShell.

```powershell
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh'
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh check'
```

The capture needs the QNX kit and the guest runner from the project build
instructions. Ubuntu needs FFmpeg, FFprobe, Tesseract with English text
recognition, DejaVu fonts and the Python Pillow package on the normal system
paths. The Python setup script installs the browser used for the console.
The patient view needs Windows Python and the executable listed in the
[patient view instructions](../sim/view3d/README.md). It uses a private
desktop and muted audio. The full size window stays beyond every screen.
The browser runs without a window.

The script uses the release checksum to check the breathing database before
reading it. Set `RESPDB_DIR` in the Ubuntu shell to reuse a copy outside the
project. Otherwise the script fetches the 613 MB release into the user's
cache. The database and all trace files stay out of the film bundle.
The script starts two fresh guests in order. It stops each after capture.

| Clip | Kind | How it was captured or drawn |
| --- | --- | --- |
| `01-beam` | Live recording rendered in 3D | The guest tracker replays a centred excerpt of RespDB signal 866 at 66 readings per second. The controller and beam run on that guest. The capture reads the console's `/state` once for every frame at 24 frames per second. It records the lamp, position, window and capture time. The patient view reads those recorded rows after the guest stops because its recorder takes a complete set of rows at startup. |
| `02-console` | Live | A fresh guest plays the same tracker input. A browser with no window records the real therapist page. |
| `03-hold` | Live | The trace eases into a steady input. The capture stops the tracker process. The page shows the lamp going off, a stale reading and a count that stops moving. |
| `04-predict` | Live | `film/predict.sh` starts two fresh guests and plays the same trace on both at once. One controller runs alone. The other runs the trained 32 reading model (`src/predictor/linear.model`) and requires a current prediction. Both are fed 25 readings per second, the rate the model was trained on. The clip stacks both live therapist pages. Beside each it shows the console's own beam duty and the beam time outside the window during the clip, counted from the live controller state: a beam on reading counts as outside when the trace position 480 ms later is outside the window. Receipt: [predict-live.json](../evidence/film/predict-live.json). The equal inside time result for all 1,147 traces is in the [prediction report](../tests/target/t6-equal-after.txt). |
| `05-gate` | Recorded replay | The first five seconds replay a timed guest shell recording. The shell runs `uname -sr` so the output leaves out the guest hostname. The next ten seconds replay the terminal of a real `bash scripts/gate.sh` run, recorded during the film build on a clean clone of the same commit, faster than real time (the clip says how much). It shows the progress lines, each row's result and the summary. The full table is saved as `gate-run.md` beside the clips. |

In the patient view, the real chest marker reading drives both the drawn chest
and the tumour position. The beam image copies the controller lamp. The dose
labels count how long the drawn beam is on in the captured frames. The
patient, tumour and beam are a model. The project is a research prototype.
It has never treated a patient.

`film/join.py` joins the clips into one film that opens on the live console and
burns in [`captions.srt`](../evidence/film/captions.srt), the only caption file.
The joined film runs 67 s.
The closing card uses `evidence/gate-13-runs.md` when present and falls back to
`evidence/gate-10-runs.md`. Pass `--record <path>` to choose a record explicitly.
Each clip is silent. The check reads a
frame every two seconds and all three stills for blocked words. The
[evidence folder](../evidence/film) holds the word report, the window survey
and a count of the patient frame readings. That count includes a file hash
to match it to the delivered clip.

`film/look.py` holds the film's colours (the console's colours are in
`src/console/web/ui.css`, the patient view's in `sim/view3d/patient.gd`).
`bash film/still.sh <output.png>` takes one real 1920 by 1080 picture of the live
therapist page from a fresh guest.

Source data is [RespDB](https://www.fdr.uni-hamburg.de/record/17691), under
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
