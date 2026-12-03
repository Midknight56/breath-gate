# Build and run

Exhale Gate is a research prototype, not a medical device. The guest programs run on the stock QNX 8.0 quick start image for x86_64. The host checks run on Ubuntu 24.04. WSL 2 with that distribution is also supported.

## Host setup

Install the QNX 8.0 Software Development Platform (SDP) with its x86_64 tools and quick start image package under `~/qnx800`. On Ubuntu, install the host packages once.

```bash
sudo apt install git make gcc qemu-system-x86 qemu-utils iproute2 openssh-client sshpass curl python3 python3-venv
```

The setup check expects KVM, the Linux interface for hardware virtualization. Your Linux user needs read and write access to `/dev/kvm`. If the device belongs to the `kvm` group and your user is missing from that group, run `sudo usermod -aG kvm "$USER"` and open a new login session.

## Get the quick start image

Run these commands from the project root in Bash. The image builder writes `ifs.bin` (the boot image) and `disk-qemu` (the raw disk) under `output/` in a new directory. Keep that directory for later runs.

```bash
source ~/qnx800/qnxsdp-env.sh
image_dir=$(mktemp -d)
(cd "$image_dir" && mkqnximage --type=qemu --arch=x86_64 --ssh-ident=none --noprompt)
export QVM_IMG="$image_dir/output"
source scripts/lib/qvm.sh
```

Run these three commands in the same shell. The last one checks for `QNX 8.0.0` and stops its guest on exit. The name defaults to `test`. Set `BG_GUEST_NAME` to use another unused name.

```bash
bash scripts/setup-check.sh --quick
bash scripts/build.sh
timeout -k 30 1200 bash -ec '
    name=${BG_GUEST_NAME:-test}
    machines=$(qvm list)
    awk -v name="$name" '\''$1 == name && $2 == "active" { used=1 }
        END { exit used+0 }'\'' <<< "$machines" ||
        { echo "Use an unused guest name." >&2; exit 1; }
    trap '\''qvm down "$name"'\'' EXIT
    trap "exit 130" INT
    trap "exit 143" TERM
    release=$(qvm up "$name" >&2 && qvm ssh "$name" uname -sr)
    printf "%s\n" "$release"
    [[ $release == "QNX 8.0.0" ]]
'
```

`make qnx` calls `qcc -Vgcc_ntox86_64` and builds the guest programs in `build/qnx/`. `make host` builds the host checks in `build/host/`. Run `make test` to run the host checks. These steps need no breathing data. See the [saved first run](evidence/fresh-start.md).

## Build the Exhale Gate boot image

Use the quick start image above for checks that copy and start their own programs. Build a separate image that starts Exhale Gate from the system startup script.

```bash
source ~/qnx800/qnxsdp-env.sh
image_dir=$(mktemp -d /tmp/exhale-image.XXXXXX)
bash scripts/build-image.sh "$image_dir"
```

Keep `output/` and the private login key in that folder outside the checkout. The image includes the beam device, controller, predictor, console and tracker. The [startup hook](src/image/post_start.exhale) runs `breath-gate.rc` and writes `/data/exhale/boot.log`. The script reads the beam as OFF before it starts the controller. The controller and predictor use `qnxuser`. The console runs under a separate user and group ID of 65534. The tracker waits for an explicit trace.

```bash
timeout -k 30 1200 bash tests/target/t12.sh
```

T12 builds and boots its own image. The beam and console attempt the denied operations during startup. The remote connection only reads the boot record, process list, beam state and logs. The check verifies zero openings and reads the actual error codes. T12 checks startup and permissions outside T9's timing load.

## One command start

After the host and image setup above, one command builds the programs, boots one fresh QNX machine, starts the beam device, the controller, the predictor and the console, and replays one RespDB breathing trace (the script fetches and checks the data on first use). It prints the console address and the live beam state every two seconds. Ctrl+C stops and removes the machine. No window opens.

```bash
bash scripts/demo.sh            # runs until Ctrl+C
bash scripts/demo.sh --seconds 30
```

## Run the sample

The tests start QNX machines with the copy of `tools/qvm` in this repo. It can run as your Linux user. It falls back to software emulation if KVM is unavailable. The optional `qvm shot` command needs the `python3-pil` package.

Each test starts a fresh machine with its own disk overlay and stops it when the test ends. The test copies the programs, runs the sample and stops its machine. Set `BG_GUEST_NAME` to choose the machine name.

```bash
BG_GUEST_NAME=breath-gate-1 timeout -k 30 1200 bash tests/target/s0_skeleton.sh
```

To skip `tools/qvm`, set `BG_GUEST_BACKEND=qemu` and provide QEMU for x86_64, KVM access, OpenSSH, sshpass, iproute2 and the stock image account. Set `QNX_IMAGE_DIR` to the directory that holds `ifs.bin` and the raw `disk-qemu` file. Local port 2222 must be free. The same test starts a private disk snapshot in the background and stops it on exit.

```bash
export QNX_IMAGE_DIR="$HOME/qsti/qemu/output"
BG_GUEST_BACKEND=qemu tests/target/s0_skeleton.sh
```

Both paths run without a window or sound. The beam device starts as root to attach its path. The device allows its owner, `qnxuser`, to send permits. Other accounts have read access. The test reads startup OFF, fresh ON and expired OFF. These observations concern a software output.

## Fetch the breathing data

The gate replays real breathing traces from RespDB. Fetch the database once (613,515,264 bytes). The script checks its MD5 before it keeps the file. Then make the two exports the gate reads. Details: [DATA.md](DATA.md) and [tools/README.md](tools/README.md).

```bash
bash scripts/fetch-respdb.sh
python=$(bash scripts/py-env.sh)
db=data/raw/open_access_rpm_signals_master.db
"$python" tools/respdb_tables.py export "$db" build/respdb-gate
"$python" tools/respdb_tables.py export "$db" build/respdb-all --all
```

The Python setup downloads the packages and browser used by the gate. If the console browser check reports missing system libraries, run `"$python" -m playwright install-deps chromium`. This may ask for administrator access.

## Run the gate

With the QNX SDP and quick start image set up above, run the quick gate. It needs no breathing data or browser setup.

```bash
bash scripts/gate.sh --quick
```

It starts fresh QNX machines and prints the same table as the full gate, with five of its thirteen rows. S0 checks a reading and an expiring permit. T3 checks permit closure, T5 checks fault holds and the journal, and T9 checks permit closure under load. T12 builds and boots the Exhale Gate image and checks startup and permissions. The table and row logs are saved under `build/gate/run.*/`. The quick gate exits 0 if all five rows pass.

In one run on a shared PC with QNX guests under QEMU, all five rows passed in 327.20 seconds, or about 5 minutes and 27 seconds. The timer started when the gate command ran, after the wait for the shared PC.

Run the full gate with both breathing data exports.

```bash
bash scripts/setup-check.sh build/respdb-gate build/respdb-all &&
    bash scripts/gate.sh build/respdb-gate build/respdb-all
```

`scripts/setup-check.sh` checks the host, image files, Python packages, browser, breathing data exports and available disk space without booting a guest. It prints a fix for each missing item and exits 1 if anything is missing. `--quick` checks what you need for the build and boot above.

`scripts/gate.sh` runs thirteen rows, in this order: T1, T2, S0, T3, T4, T5, T6, T7, T8, T9, T10, T11 and T12. Each row that needs QNX starts its own fresh machine. The gate uses the environment from `scripts/py-env.sh` and writes the table to `build/gate/run.*/report.md`. It exits 0 only when all thirteen rows pass. A failed row, or a row skipped because an export is missing, makes it exit 1. S0 on its own exits 0 on success.

T11 pauses, resumes and kills the predictor during one breathing trace with prediction required. It checks that readings keep arriving and counts beam openings and journal holds in each phase.

T12 checks stack startup and the permission policy on the Exhale Gate boot image. It needs no breathing data. See the [saved boot check](tests/target/t12-after.txt).

## Add a package

Keep each package's build rules in a `.mk` file under its owned source folder. The top Makefile includes `src/*/*.mk`, `src/*/*/*.mk` and `sim/*/*.mk`. Append program targets to `QNX_BINS` or `HOST_BINS`. Give each target its sources and header prerequisites. Use `QNX_CC` or `HOST_CC`, `CPPFLAGS` and `CFLAGS`. Use `build/qnx` or `build/host` as an order only prerequisite.

Host checks named `tests/host/test_*.c` and `tests/host/test_*.sh` run automatically. A package can keep a check in its own source tree by appending its executable to `HOST_TESTS` or its shell script to `HOST_SHELL_TESTS` in its fragment. The runner is `tests/host/test.h`. The timing package owns fragments whose names start with `timing`. No package needs to edit the top Makefile.
