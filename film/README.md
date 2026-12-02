# Breath Gate film

Run from the project root in PowerShell.

```powershell
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh'
wsl.exe -d Ubuntu-24.04 -- bash -lc 'bash film/make.sh check'
```

The capture needs the QNX kit and the guest runner from the project build
instructions. It also needs Windows Python and the patient view executable
listed in the [patient view instructions](../sim/view3d/README.md).
The launch uses a private desktop and muted audio. The full size window stays
beyond every screen. The browser runs without a window.

The script uses the release checksum to check the breathing database before
reading it. Set `RESPDB_DIR` in the Ubuntu shell to reuse a copy outside the
project. Otherwise the script fetches the 613 MB release into the user's
cache. The database and the temporary trace files stay out of the film
bundle. Set `BG_FILM_TOOLS` to use a folder with media tools in its `bin`
directory. If the media tools are missing, the script can extract the
required Ubuntu packages to its temporary folder without a system install.

| Clip | What was captured |
| --- | --- |
| Patient view | The existing 3D view replays ten seconds from RespDB signal 866. The chest trace is centred and scaled to fit the view. The patient model delays and scales it to move the tumour. The film cue reads the model position and lights the beam inside the target. |
| Therapist console | The guest tracker replays the same centred trace at its nominal rate of 66 readings per second. The browser records the live console. |
| Sensor hold | The trace eases into a steady input before the capture stops the tracker process. The console shows the lamp going off, a stale reading and a count that stops moving. |
| Prediction | The card reads the equal inside time result from the [prediction report](../tests/target/t6-equal-after.txt). The prediction run widened each decision window edge by about 0.50 mm to hold inside time fixed. |
| Fresh starts | The card reads the [three recorded runs](../evidence/gate-3-runs.md). The capture checks the saved results before drawing the card. |

On the filmed console, the capture fits the panels on one screen and replaces
the word “sample” with “reading,” including in the hold reason. The page still
gets its data from the guest. The patient, tumour and beam are a model.
The real recording measures a chest marker. This is a research prototype,
not a medical device.

Join the five numbered clips in order. Import
[`captions.srt`](../evidence/film/captions.srt) for the joined film. Each clip is
silent. The check reads a frame every two seconds and all three stills for
blocked words. The report and window survey are in [the evidence
folder](../evidence/film).

Source data is [RespDB](https://www.fdr.uni-hamburg.de/record/17691), under
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
