#!/usr/bin/env bash
# Boot the stock raw disk. All guest writes stay in a temporary snapshot.
set -eu
IMG=${1:?usage: scripts/run-qemu.sh IMAGE_OUTPUT_DIR}
shift
exec "${QEMU:-qemu-system-x86_64}" -smp 2 -m 2G -enable-kvm -cpu host -snapshot \
  -drive file="$IMG/disk-qemu",if=ide,format=raw \
  -netdev "user,id=net0,hostfwd=tcp:127.0.0.1:${BG_SSH_PORT:-2222}-:22" -device virtio-net-pci,netdev=net0 \
  -kernel "$IMG/ifs.bin" -serial stdio -monitor none -vga none -display none \
  -object rng-random,filename=/dev/urandom,id=rng0 -device virtio-rng-pci,rng=rng0 "$@"
