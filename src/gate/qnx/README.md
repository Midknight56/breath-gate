# Guest gate

Run the gate and tracker as `qnxuser`, the stock account that owns `/dev/beam`. Run the console as the stock `user1` account. Its user and group IDs are both 1001. T4 verifies that `user1` can read `STATE` and the beam state. Only the writer account can send samples and predictions. The gate offers no direct permit request.

The default window is minus 3 to plus 3 mm. Samples expire at 100 ms. A permit lasts at most 100 ms. A matching fresh prediction can hold the output. Use `--require-prediction` to hold until a fresh prediction agrees. Use `--phase` to select the first 40 percent of a measured breath.

The gate appends its transitions to `gate-journal.csv` in its working directory. Set `BG_JOURNAL` to select a different file. Each row contains the guest monotonic time in ns, the beam state as 0 or 1, and the numeric reason from `include/bg_msgs.h`. Use a fresh file to retain the transitions for a single run.

## Run T4

In Ubuntu, export the fixed RespDB list as described in [the trace guide](../../../tools/README.md). From the repository root, pass the export directory to the test.

```bash
BG_GUEST_NAME=breath-gate-g2-1 bash src/gate/qnx/t4.sh build/respdb-gate
```

Pass `--smoke` to run the account, request, clock, journal and S0 checks without the dataset. The script stops the named guest on exit.

The full check reads every sample in the fixed list of 200 traces. It starts a fresh controller for each recording. It derives each capture time from the sample number and the trace rate. The replay clock advances to that time on each sample. The test reads the simulated beam after each step. It requires zero open steps outside the amplitude window and at least 10 percent open steps inside it. The paced calibration opened 13.13 percent of the steps inside the window.

The same sweep runs in phase mode and in required prediction mode on the first 10 traces of each rate. The phase check uses the first 40 percent of the measured cycle. The prediction check supplies the position interpolated from the recording 90 ms ahead. This input tests the gate's prediction rules. Each mode reports how often the beam opens inside its window and how many times it opens outside.

The duty checks use 60 seconds of each trace at 25 and 66 samples per second. The opening steps retain the original window checks. The test also checks that the beam stays off outside the window throughout both slices. It reports the share of all steps with the beam open. Add `--calibrate` after the data directory to repeat the floor calibration on five slices of each rate.

The saved failing run used `--legacy-sweep`. That mode timestamps samples as they are sent and applies the same 10 percent floor.

T4 builds a separate `gate-core-test` executable. The replay clock takes effect only with `--test-clock`. The normal `gate-core` executable refuses the option. A clock advance without a sample uses a private test request restricted to the writer account. The replay clock governs decisions and permit expiry in the test controller. The simulated device keeps its own expiry timer.
