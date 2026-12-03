id: permit-that-expires
title: A permit that expires: fail safe outputs with a QNX resource manager
summary: Build a QNX device that turns a simulated output on. Watch it turn off when a permit expires or its client dies.
categories: Getting Started
tags: intermediate
platforms: QEMU, Windows (WSL)
published: 2026-12-02
status: published
authors: Adrian Ferguson
feedback_link: https://github.com/qnx/codelabs/issues

# A permit that expires: fail safe outputs with a QNX resource manager
## Introduction
Duration: 1:00

A resource manager is a QNX server that handles requests to a path such as `/dev/permit`. In this lab, a permit lets the server turn on a simulated output for five seconds. The client renews the permit once a second. The server turns the output off when it reaches the deadline or loses the client that holds the permit.

Exhale Gate is a research prototype, not a medical device. This lab uses a simulated output and makes every permit as it runs.

### Prerequisites

* Ubuntu 24.04 in Windows Subsystem for Linux (WSL). Start a fresh terminal and use it for every step. Install the `openssh-client` and `sshpass` packages.
* The QNX 8.0 Software Development Platform at `~/qnx800` and a local copy of Exhale Gate. Open the project root in your terminal.
* A fresh x86_64 QNX 8.0 Quick Start Target Image in QEMU. Follow the [QNX guide for WSL](https://qnx.github.io/codelabs/qsti-qemu-on-wsl/index.html) to get the image. Skip the bridge setup. When you start QEMU, replace the bridge argument with `-netdev user,id=net0,hostfwd=tcp:127.0.0.1:2222-:22`. Set `-display none` and use `-device virtio-vga` for a run without a window. Use the image's `qnxuser` account.

---
## Build the server and client
Duration: 2:00

`qcc` builds the two C programs for the guest. `permit.h` defines the path and the two requests. `permitd.c` owns the output. `permit.c` sends a renewal or reads the output state. Build in a temporary folder on the host.

```bash
set -eo pipefail
work=$(mktemp -d)
trap 'rm -r -- "$work"' EXIT
source ~/qnx800/qnxsdp-env.sh > /dev/null
qcc -Vgcc_ntox86_64 -std=gnu11 -Wall -Wextra -Werror codelab/permitd.c -o "$work/permitd"
qcc -Vgcc_ntox86_64 -std=gnu11 -Wall -Wextra -Werror codelab/permit.c -o "$work/permit"
printf 'Built the server and client.\n'
```

```text
Built the server and client.
```

---
## Copy the programs to the guest
Duration: 2:00

Use `scp` to copy the programs over a secure shell connection. Enter the guest account password at the prompt. To use another forwarded port, set `QSTI_PORT` before you run this step.

<!-- fresh guest -->

```bash
if [[ ! -v SSHPASS ]]; then
    read -rsp 'Guest password: ' SSHPASS
    printf '\n'
fi
export SSHPASS
port=${QSTI_PORT:-2222}
options=(-o StrictHostKeyChecking=accept-new -o LogLevel=ERROR -o "UserKnownHostsFile=$work/known_hosts" -o ConnectTimeout=8 -o ServerAliveInterval=5 -o ServerAliveCountMax=2)
guest() { sshpass -e ssh "${options[@]}" -p "$port" qnxuser@127.0.0.1 "$@"; }
admin() { guest "sudo -S -p '' sh -c '$1'" <<< "$SSHPASS"; }

remote=$(guest 'mktemp -d /tmp/permit.XXXXXXXX')
sshpass -e scp -q "${options[@]}" -P "$port" "$work/permitd" "$work/permit" "qnxuser@127.0.0.1:$remote/"
guest "chmod 700 '$remote/permitd' '$remote/permit'"
printf 'Copied the programs to the guest.\n'
```

```text
Copied the programs to the guest.
```

---
## Read the starting state
Duration: 1:00

Start the server as root so it can register the device path. The device lets `qnxuser` renew a permit. `permit status` opens a separate connection and reads the state with `devctl`, which sends a request to the device.

```bash
admin "cd $remote && { ./permitd </dev/null >service.log 2>&1 & echo \$! >service.pid; }"
guest 'waitfor /dev/permit 10'
guest "'$remote/permit' status"
```

```text
OFF
```

---
## Let the permit expire
Duration: 2:00

Run the client and read `ON`. Wait past the first permit deadline while the client keeps renewing. Then send `STOP`, which pauses the client and keeps its connection open. Wait for the server to log `OFF expired` before reading the state again. That order shows that the server acted without a status request. Confirm the paused client still exists, then remove it.

The server arms a timer for each new deadline. The timer sends a pulse [a small message] to the server. The handler checks the current deadline so that a pulse queued before a renewal cannot end a fresh permit.

```bash
start_client() {
    client=$(guest "cd '$remote' && { ./permit renew </dev/null >client.log 2>&1 & echo \$!; }")
}
wait_for_line() {
    guest "cd '$remote' && for attempt in 1 2 3 4 5 6 7 8 9 10; do
        if $1 | grep -Fx '$2'; then exit 0; fi
        sleep 1
    done
    cat service.log client.log >&2
    exit 1"
}

start_client
wait_for_line './permit status' ON
guest "sleep 6; '$remote/permit' status && kill -STOP $client" | grep -Fx ON
wait_for_line 'cat service.log' 'OFF expired'
guest "kill -0 $client && '$remote/permit' status && kill -KILL $client"
```

```text
ON
ON
OFF expired
OFF
```

---
## Kill a client with a live permit
Duration: 2:00

Start a new client. Use `KILL` while its permit is live. The client leaves without closing the device itself. The server's `close_ocb` handler runs when the last handle for that open is gone. It compares that open with the current holder and clears only that holder's permit.

```bash
start_client
wait_for_line './permit status' ON
guest "kill -KILL $client"
wait_for_line 'cat service.log' 'OFF client gone'
guest "'$remote/permit' status"
test "$(guest "cat '$remote/service.log'")" = $'ON renewed\nOFF expired\nON renewed\nOFF client gone'
```

```text
ON
OFF client gone
OFF
```

The full log check confirms that the first client stayed on during renewal. It also confirms that the second client lost its permit through close before the deadline.

---
## Stop the server
Duration: 1:00

Stop the server and remove the guest files. Then stop the QEMU session.

```bash
server=$(guest "cat '$remote/service.pid'")
admin "kill $server"
guest 'for attempt in 1 2 3 4 5; do
    if [ ! -e /dev/permit ]; then exit 0; fi
    sleep 1
done
exit 1'
guest "rm -f '$remote/permit' '$remote/permitd' '$remote/service.pid' '$remote/service.log' '$remote/client.log' && rmdir '$remote'"
unset SSHPASS
rm -r -- "$work"
trap - EXIT
printf 'Lab server stopped.\n'
```

```text
Lab server stopped.
```
