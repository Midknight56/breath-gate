# Beam permit check

Run T3 from the project root in Ubuntu with the QNX kit and named test machine runner.

```bash
bash src/beam/t3.sh l6-sol-b-1
```

Add `--with-s0` after the machine name to run the original one sample check on the same machine.

The beam starts a timer when it accepts a permit. The timer sends a pulse, a short internal message, when the permit expires. The beam records the time it turns OFF. The read only status command returns that record.

T3 checks that the simulated output starts OFF. It grants a permit and checks that a zero lifetime closes it at once. It rejects a short request, a lifetime above the cap, a hold reason on a positive permit and an unknown reason. An account with read access can see the output and cannot grant a permit.

T3 uses a new sender for each trial. An independent reader first sees the grant. The test then kills 500 senders and stops 500 senders. The stopped senders keep their device open until after the check. No reader contacts the beam between the loss and the bound.

Every trial needs a recorded transition to OFF within 70 ms of the grant. Each permit lasts 40 ms, leaving 30 ms for the beam to handle expiry. The test checks the time the beam recorded its transition. It also opens the public device and reads OFF. This bound applies to the trial runs.
