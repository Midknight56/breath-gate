# Controller timing test

T7 plays a fixed ten sample trace through a fresh demo controller. The trace enters and leaves the default amplitude window once. The two reference times come from the samples at those crossings. The report pairs them in order with the controller journal entries.

The error is the observed time minus the expected time. A negative value is early. Each transition passes when its absolute error is at most 100 ms. Every transition must pass for the overall result to pass.

## Run T7

Run these commands in Ubuntu from the project root. The first test checks the report with fixed early and late inputs. The second test runs on a named guest and reads the generated report through the console. Its guest and temporary build are removed after the test.

```bash
make build/host/bg-timing-report
bash src/console/timing_t7.sh
bash src/gate/qnx/timing_guest.sh
```

## Run the trace in the demo

Use a fresh controller with the default settings and a new journal. Keep other sample senders stopped during the timing test. Run the trace as the controller writer account.

```sh
BG_JOURNAL=timing-journal.csv gate-core &
waitfor /dev/name/local/breath-gate 10
bg-timing-trace timing-expected.csv
bg-timing-report timing-expected.csv timing-journal.csv controller-report.html
chmod 644 controller-report.html
```

Give the console reader account access to the journal. Set the console's report file argument to the full path of `controller-report.html`. Open `/timing` to read the report.

The reference file has one row per transition. Each row contains the sample time in ns and the beam state. The journal adds a reason code. Both files use the same clock. Use a distinct report path. A successful report write returns status zero for either measured result. Missing or invalid transitions return a nonzero status and leave any previous report in place.
