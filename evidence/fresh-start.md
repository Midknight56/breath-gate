# First run from an installed QNX kit

3 December 2026. Research prototype, not a medical device.

Ubuntu 24.04.5 LTS under WSL, the QNX 8.0 SDP, and the Ubuntu host packages were already installed. The clone under `/tmp`, the quick start image directory, the Python environment, the Chromium download directory and both RespDB exports were new. The RespDB database was downloaded into the clone and verified there.

The commands below ran in the fresh clone. The image and boot commands came from [BUILD.md](../BUILD.md#get-the-quick-start-image). Download progress and most compiler lines are omitted. The boot used `BG_GUEST_NAME=breath-gate-g12-1` and the shared guest registry so its active count included other work.

## Clone and build the image

```text
$ git clone --branch fresh-start --single-branch /mnt/d/Projects/qnx-entries/breath-gate /tmp/breath-gate-w12.IWyRuC/repo
Cloning into '/tmp/breath-gate-w12.IWyRuC/repo'...
done.
$ cd /tmp/breath-gate-w12.IWyRuC/repo
$ git log -1 --format='Checked out %h (%s)'
Checked out bba6d06 (Build the quick start image from a fresh setup)
$ git status --porcelain

$ source ~/qnx800/qnxsdp-env.sh
$ image_dir=$(mktemp -d)
$ (cd "$image_dir" && mkqnximage --type=qemu --arch=x86_64 --ssh-ident=none --noprompt)
Building disk
Generating system partition . . .
Generating data partition . . .
Generating ifs . . .
Building boot partition . . .
Building disk . . .
Target type: qemu
Architecture: x86_64
$ export QVM_IMG="$image_dir/output"
$ source scripts/lib/qvm.sh
QVM_IMG=/tmp/tmp.U4VCoYpAG4/output
$ ls -lh "$QVM_IMG/ifs.bin" "$QVM_IMG/disk-qemu"
-rw-r--r-- 1 qnx qnx 150M Dec  3 06:13 /tmp/tmp.U4VCoYpAG4/output/disk-qemu
-rw-r--r-- 1 qnx qnx  11M Dec  3 06:13 /tmp/tmp.U4VCoYpAG4/output/ifs.bin
```

## Quick setup check and build

```text
$ bash scripts/setup-check.sh --quick
PASS QNX SDP environment
PASS qcc x86_64 compiler
PASS mkqnximage
PASS mkifs
PASS mkqnx6fsimg
PASS diskimage
PASS make
PASS gcc
PASS Guest runner
PASS qemu-img
PASS QEMU for x86_64
PASS sshpass
PASS ssh
PASS scp
PASS ss
PASS flock
PASS python3
PASS Python sqlite3
PASS KVM
PASS Image folder /tmp/tmp.U4VCoYpAG4/output
PASS Image ifs.bin
PASS Raw image disk-qemu
PASS Free disk for the image (1 GiB)
PASS Free disk for builds (1 GiB)
PASS Free disk for temporary files (1 GiB)
PASS Free disk for guest state (1 GiB)
All setup checks passed.
$ bash scripts/build.sh
mkdir -p build/qnx
qcc -Vgcc_ntox86_64 -Iinclude -Isrc/gate/core -Isim/headless -Itests/host -std=gnu11 -O2 -Wall -Wextra -Werror -MMD -MP src/beam/beam_main.c -o build/qnx/beam
mkdir -p build/host
gcc -Iinclude -Isrc/gate/core -Isim/headless -Itests/host -std=gnu11 -O2 -Wall -Wextra -Werror -MMD -MP src/console/timing_report.c -o build/host/bg-timing-report
```

The build exited 0. `make test` also exited 0, including the T2 result of 4,305 checks with zero failures. The T1 gate row also ran on its own.

```text
$ make -s test-t1
T1: 121 checks, 0 failures
```

## Breathing data and full setup check

```text
$ export BG_PY_ENV="$PWD/build/gate-python" PLAYWRIGHT_BROWSERS_PATH="$PWD/build/browser" PIP_NO_CACHE_DIR=1
$ bash scripts/fetch-respdb.sh
Verified 3cca57d393d5be55d803db70ade9c5b5  data/raw/open_access_rpm_signals_master.db
$ python=$(bash scripts/py-env.sh)
Chrome Headless Shell 159.0.8154.6 (playwright chromium-headless-shell v1255) downloaded to /tmp/breath-gate-w12.IWyRuC/repo/build/browser/chromium_headless_shell-1255
$ db=data/raw/open_access_rpm_signals_master.db
$ "$python" tools/respdb_tables.py export "$db" build/respdb-gate
Train: 166 patients, 718 usable signals. Test: 251 patients, 1147 usable signals.
Fixed gate list: 200 signals. Excluded: 646 signals (258 from source records, 388 from sample checks).
$ "$python" tools/respdb_tables.py export "$db" build/respdb-all --all
Train: 166 patients, 718 usable signals. Test: 251 patients, 1147 usable signals.
Fixed gate list: 200 signals. Excluded: 646 signals (258 from source records, 388 from sample checks).
$ bash scripts/setup-check.sh build/respdb-gate build/respdb-all
PASS QNX SDP environment
PASS qcc x86_64 compiler
PASS mkqnximage
PASS mkifs
PASS mkqnx6fsimg
PASS diskimage
PASS make
PASS gcc
PASS Guest runner
PASS qemu-img
PASS QEMU for x86_64
PASS sshpass
PASS ssh
PASS scp
PASS ss
PASS flock
PASS python3
PASS Python sqlite3
PASS KVM
PASS Image folder /tmp/tmp.U4VCoYpAG4/output
PASS Image ifs.bin
PASS Raw image disk-qemu
PASS Free disk for the image (1 GiB)
PASS Free disk for builds (1 GiB)
PASS Free disk for temporary files (1 GiB)
PASS Free disk for guest state (1 GiB)
PASS Git
PASS curl
PASS Python venv and pip installer
PASS Gate Python (NumPy and pandas)
PASS Console browser (Playwright and Chromium)
PASS Fixed export (gate.tsv and traces)
PASS Full export (signals.tsv and traces)
PASS Full export (split.tsv)
PASS Free disk for gate report (1 GiB)
PASS Free disk for the gate Python environment (1 GiB)
All setup checks passed.
```

The full setup check exited 0. With a missing image path, the check printed three `MISSING` lines and exited 1. The same happened with two missing export directories.

## Guest boot

The first attempt reached the limit when another guest started between the list check and the boot. No guest from this run started. The same boot command succeeded later, with nine active guests in the shared list. The version check exited 0, and a final list check confirmed shutdown.

```text
$ export BG_GUEST_NAME=breath-gate-g12-1
$ timeout -k 30 1200 bash -ec '
    name=${BG_GUEST_NAME:-test}
    machines=$(qvm list)
    awk -v name="$name" '\''$2 == "active" { count++; if ($1 == name) used=1 }
        END { exit (used || count > 10) }'\'' <<< "$machines" ||
        { echo "Use an unused guest name and wait until at most 10 guests are active." >&2; exit 1; }
    trap '\''qvm down "$name"'\'' EXIT
    trap "exit 130" INT
    trap "exit 143" TERM
    export QVM_MAX=${QVM_MAX:-11}
    if (( QVM_MAX > 11 )); then QVM_MAX=11; fi
    release=$(qvm up "$name" >&2 && qvm ssh "$name" uname -sr)
    printf "%s\n" "$release"
    [[ $release == "QNX 8.0.0" ]]
'
Active guests before boot: 9
breath-gate-g12-1 up: ssh port 22200 (6 s)
QNX 8.0.0
$ qvm list
breath-gate-g12-1 inactive
```

The list output above shows only the guest used in this run.
