# Build and run

Exhale Gate is a research prototype, not a medical device. The guest programs run on the stock QNX 8.0 quick start image for x86_64. The host checks run on Ubuntu 24.04. WSL 2 with that distribution is also supported.

## Build

Install the QNX 8.0 Software Development Platform and the x86_64 quick start image. On Ubuntu, provide Bash, GNU Make, gcc and Python 3 with SQLite support. Run the following from the project root.

```bash
source ~/qnx800/qnxsdp-env.sh
scripts/build.sh
make test
```

`make qnx` calls `qcc -Vgcc_ntox86_64`. It builds `beam`, `gate-core` and `tracker-in` in `build/qnx/`. `make host` builds the plain C host checks in `build/host/`, including the patient model, the gate core and the predictor. `make test` runs the host checks. These commands need no breathing data.

## One command start

After the SDK, the image and `tools/qvm` setup below, one command builds the programs, boots one fresh QNX machine, starts the beam device, the controller, the predictor and the console, and replays one RespDB breathing trace (the script fetches and checks the data on first use). It prints the console address and the live beam state every two seconds. Ctrl+C stops and removes the machine. No window opens.

```bash
bash scripts/demo.sh            # runs until Ctrl+C
bash scripts/demo.sh --seconds 30
```

## Run the sample

The tests start QNX machines with `tools/qvm`, a copy kept inside this repo. It needs no root and no systemd, and it runs without KVM when KVM is missing (slower). Install its packages and point it at the quick start image:

```bash
sudo apt install qemu-system-x86 qemu-utils sshpass python3-pil
export QVM_IMG="$HOME/qsti/qemu/output"   # the folder that holds ifs.bin and disk-qemu
```

Each test starts a fresh machine with its own disk overlay and stops it when the test ends. The test copies the programs, runs the sample and stops its machine. Set `BG_GUEST_NAME` to choose the machine name.

```bash
BG_GUEST_NAME=breath-gate-1 tests/target/s0_skeleton.sh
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
scripts/fetch-respdb.sh
python3 -m venv build/respdb-env
build/respdb-env/bin/pip install pandas==2.2.3
db=data/raw/open_access_rpm_signals_master.db
build/respdb-env/bin/python tools/respdb_tables.py export "$db" build/respdb-gate
build/respdb-env/bin/python tools/respdb_tables.py export "$db" build/respdb-all --all
```

## Run the gate

```bash
bash scripts/gate.sh build/respdb-gate build/respdb-all
```

`scripts/gate.sh` runs twelve rows, in this order: T1, T2, S0, T3, T4, T5, T6, T7, T8, T9, T10 and T11. Each row that needs QNX starts its own fresh machine. The gate makes its own Python environment outside the repo. It writes the table to `build/gate/run.*/report.md`. It exits 0 only when all twelve rows pass. A failed row, or a row skipped because an export is missing, makes it exit 1. S0 on its own exits 0 on success.

T11 pauses, resumes and kills the predictor during one breathing trace with prediction required. It checks that readings keep arriving and counts beam openings and journal holds in each phase.

## Add a package

Keep each package's build rules in a `.mk` file under its owned source folder. The top Makefile includes `src/*/*.mk`, `src/*/*/*.mk` and `sim/*/*.mk`. Append program targets to `QNX_BINS` or `HOST_BINS`. Give each target its sources and header prerequisites. Use `QNX_CC` or `HOST_CC`, `CPPFLAGS` and `CFLAGS`. Use `build/qnx` or `build/host` as an order only prerequisite.

Host checks named `tests/host/test_*.c` and `tests/host/test_*.sh` run automatically. A package can keep a check in its own source tree by appending its executable to `HOST_TESTS` or its shell script to `HOST_SHELL_TESTS` in its fragment. The runner is `tests/host/test.h`. The timing package owns fragments whose names start with `timing`. No package needs to edit the top Makefile.
