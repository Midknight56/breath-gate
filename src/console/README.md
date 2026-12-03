# Exhale Gate console

The therapist page shows the beam lamp, hold reason, active gate window and samples processed. The breathing curve shows the last 25 seconds of position samples seen by the page. The page requests STATE every 200 ms while active. It skips a request if the last one is still in progress. The shaded band marks the position bounds in millimetres. In phase mode the gate window label shows the phase range. The strip below the curve uses the beam transition journal. The physicist page shows the active gate setup and run counts.

Build the console with the QNX kit from the project root in Ubuntu.

```bash
source ~/qnx800/qnxsdp-env.sh
make build/qnx/bg-console
```

On the guest, start the beam and gate. Copy the files from `src/console/web` into one directory. Give the console account read access to those files, the gate journal and the generated timing report. Keep these files under the control of their owners.

Run the console under a separate unprivileged account. It checks that this account cannot open the beam for writing. The writer account name is set in `server.c`. Use a local address or the private demo network.

```sh
bg-console 127.0.0.1 8080 /path/to/web /path/to/gate-journal.csv /path/to/controller-report.html
```

Open `/` for the therapist page, `/physicist` for the setup and `/timing` for the controller report. The last argument is a self contained HTML report from the timing test. The report page shows a file unavailable message if the report is missing. The live pages clear current values if the gate stops replying.

## T8

Install the browser test tools outside the project. Run the test from the project root in Ubuntu. It builds into a temporary directory, runs the server on a named guest and uses a browser with no visible window. It uses a small timing report fixture to check how the page loads a report. The test stops its guest on exit.

```bash
python3 -m venv /tmp/breath-gate-g4-env
/tmp/breath-gate-g4-env/bin/pip install playwright
export PLAYWRIGHT_BROWSERS_PATH=/tmp/breath-gate-g4-browsers
/tmp/breath-gate-g4-env/bin/playwright install chromium --only-shell
BG_T8_PYTHON=/tmp/breath-gate-g4-env/bin/python bash src/console/test_guest.sh
```
