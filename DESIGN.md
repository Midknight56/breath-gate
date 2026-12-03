# Exhale Gate

Exhale Gate is a research prototype, not a medical device. The beam in this project is a software state. S0 sends one chest position and reads that state on the guest.

## Why it matters

Lung cancer had almost 2.5 million new cases in 2022 ([GLOBOCAN 2022](https://pubmed.ncbi.nlm.nih.gov/38572751/)). About half of new cancer patients have a reason for external beam radiotherapy (48.3 %, [Barton and others, 2014](https://pubmed.ncbi.nlm.nih.gov/24833561/)). Lung tumours move with the breath: 78 % of tumour markers moved less than 1 cm and some more than 2 cm in the study shown by [AAPM Task Group 76](https://www.aapm.org/pubs/reports/RPT_91.pdf) (page 13). The same report advises motion management when a tumour moves more than 5 mm.

The user is the radiation therapist at the treatment machine in a lung cancer clinic. The unit we report for that person is beam time outside the window. In the replay of 1,147 held out traces it went from 48.3 % with no prediction to 39.2 % with prediction, at the same 18,736 s of beam time inside: for each minute of beam inside, 56 s outside became 39 s. [The lag sweep](tests/target/lag-sweep-after.txt) repeats this at 0, 100, 200, 300 and 480 ms of tumour lag. The share outside is highest at 0 ms (48.3 % off, 35.2 % on at the same window) and falls as the lag grows, so the reported case is the worst one. Research prototype, not a medical device. Saved sources: [docs/research](docs/research/README.md).

## Parts

| Part | Role |
| --- | --- |
| Tracker | Reads a trace at its recorded rate. Sends chest position and capture time. S0 accepts one position on the command line. |
| Gate | Checks the measured breath and the interlocks. Renews or withholds a short permit. The planned controller has high priority. |
| Beam device | Owns the simulated output at `/dev/beam`. It uses its own clock to decide whether its permit is fresh. |
| Predictor | Offers a future chest position with a sequence number and time. It runs at low priority. A late answer cannot open the beam. |
| Interlocks | Hold on stale input, a sudden jump, irregular breathing or baseline drift. Process loss and operator hold have separate reasons. |
| Console | Reads state for the therapist and physicist pages. Shows the trace, window, lamp, progress and reason for a hold. |
| Timing test | Feeds a known trace and reports the error in our controller against the planned 100 ms reference. |
| Host model | Steps a virtual tumour and credits enabled time inside or outside the model target. The view renders that model for the film. |
| Journal | Records each change in beam state with time and reason. |
| Codelab | Explains the expiring permit using the simulated device. |

Amplitude mode uses a closed interval of chest positions in mm. Phase mode selects an interval within a breath. Phase zero is the start of inhalation. The phase increases through one million parts per cycle, then wraps to zero. A start greater than the end selects an interval that crosses zero. Both edges count. S0 uses only the amplitude band from minus 3 to plus 3 mm.

## Messages

The field layouts are in `include/bg_msgs.h`. Local messages use the guest's native byte order. Wire version 0.1 reserves zero for unused header fields. Positions are finite 64 bit floating point numbers in mm. Times in ns share the guest monotonic clock. A host simulation supplies its own clock in the same units.

| Message | Sender and recipient | Contract |
| --- | --- | --- |
| SAMPLE | Tracker to gate | Header, sequence number, quality and capture time, followed by the measured position. Quality 1 means good. The tracker advances the number for each sample. |
| PREDICTION | Predictor to gate | Header, matching sample number, delay in ms, time made and position predicted for the capture time plus the delay. |
| PERMIT | Gate to beam | Device command `BG_DCMD_PERMIT` carries a permit number, lifetime in ms and reason. There is no extra payload header. Zero lifetime closes the output. A positive lifetime requires reason zero. The beam measures lifetime from receipt. S0 caps it at 250 ms. |
| STATE | Console to gate | Send the STATE header alone. The reply includes the mode, both window definitions, observed beam state, hold reason, duty in parts per million and counts since startup. Duty is the fraction of elapsed observation time spent on. |

SAMPLE and PREDICTION use synchronous requests with an empty success reply. STATE returns one complete snapshot. An unsupported request returns an error. In S0 only SAMPLE and PERMIT have handlers. Each fresh open and read of the beam device returns one line, `ON` or `OFF`.

## Design decisions

1. The output starts off. Only an unexpired permit can open it. Loss of renewal lets it close by itself.
2. The host model alone knows the tumour position. It counts one fixed step of dose time for each enabled step. The gate sees only the chest signal.
3. Timing reports measure our own controller code.
4. Fetch RespDB separately and link its source record. Split training and test sets by patient. Keep that split in a file.
5. The film shows the virtual model and names no real machine or maker. Use the description “research prototype, not a medical device”.
6. Train on the host. Run inference on the guest using a small plain C model or the available inference runtime.
7. The planned gate has no network access. The planned console account can read state and cannot write permits. S0 has no console or network code in the gate. It exercises the device file permissions. It does not install a process security policy.

The plain C gate takes an injected clock so tests can advance time without sleeping. See `src/gate/core/gate_core.h`. The seed, step duration, lag, scale and model target belong to the patient model in `sim/headless/patient.h`. Both headers define interfaces for later packages.

## Timing in clinic terms

| What | Time | Where it comes from |
| --- | --- | --- |
| A clinic gated system, marker seen to beam on | 90 ms | [AAPM Task Group 76, page 58](docs/research/aapm-tg76-excerpts.txt) |
| A clinic linac, measured gate-on delay | 139 ms (MV), 92 ms (kV) | [Med Phys 2015](docs/research/gating-delay-2015-abstract.txt) |
| Delay the report says must be corrected | over 0.5 seconds | [AAPM Task Group 76, page 39](docs/research/aapm-tg76-excerpts.txt) |
| Our controller, largest decision error in T7 | 0.072933 ms | [T7 on a guest](src/gate/qnx/timing_guest_after.txt) |
| Our beam, permit close bound in T3 and T9 | 91 ms (40 ms permit, 1 ms tick, 50 ms for the guest to get a turn) | [bound and reason](evidence/permit-expiry.md) |

Even a permit that closes right at the 91 ms bound is the same size as the delays clinic systems already work with, 90 ms to 139 ms from signal to beam on ([bound](evidence/permit-expiry.md), [90 ms](docs/research/aapm-tg76-excerpts.txt), [139 ms](docs/research/gating-delay-2015-abstract.txt)). We did not find a sourced tumour speed, so we give this in time, not in mm. These are timings of our own program under QEMU on a shared PC; they are not a measure of QNX.
