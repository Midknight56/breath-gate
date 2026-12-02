# Guest gate

Run the gate and the tracker as the beam writer account, `qnxuser` on the stock guest. Run the console under a separate account. The console can read `STATE`. The gate checks the sender account on each sample and prediction. It has no message that grants a permit directly.

The default window is minus 3 to plus 3 mm. Samples expire at 100 ms. A permit lasts at most 100 ms. A matching fresh prediction can hold the output. Use `--require-prediction` to hold until a fresh prediction agrees. Use `--phase` to select the first 40 percent of a measured breath.

The gate appends its transitions to `gate-journal.csv` in its working directory. Set `BG_JOURNAL` to select a different file. Each row contains the guest monotonic time in ns, the beam state as 0 or 1, and the numeric reason from `include/bg_msgs.h`. Use a fresh file to retain the transitions for a single run.

## Run T4

In Ubuntu, export the fixed RespDB list as described in [the trace guide](../../../tools/README.md). From the repository root, pass the export directory to the test.

```bash
BG_GUEST_NAME=l6-sol-b-1 bash src/gate/qnx/t4.sh build/respdb-gate
```

Pass `--smoke` to run the request, lease, journal and S0 checks without the dataset. Both modes stop the named guest on exit.

The full check reads every sample in the fixed 200 trace list. It starts a fresh controller for each recording so the learned baseline stays with that recording. It submits the samples as fast as the guest accepts them and reads the simulated output for each step. The accelerated pass checks that the beam stays off outside the amplitude window.

The duty checks use two second slices at the original rates. They select the first slice at each rate with the expected window occupancy and with no trough or jump. The planning slice expects zero open steps because its positions are outside the default window. The treatment slice expects 30 to 50 percent open steps. Both checks compare the actual output with the window at every step.
