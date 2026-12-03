#!/usr/bin/env bash
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
set -euo pipefail
cd "$(dirname "$0")/.."
: "${QNX_TARGET:?Source the QNX kit environment first}"

image=$(realpath -m -- "${1:?Supply a new or empty image folder outside this checkout}")
checkout=$(pwd -P)
if [[ -L src ]]; then
    checkout=$(dirname -- "$(realpath -- src)")
fi
case "$image/" in
    "$checkout/"*|"$(pwd -P)/"*) echo 'Image folder must be outside the checkout' >&2; exit 1 ;;
esac
mkdir -p -- "$image"
if [[ -n $(find "$image" -mindepth 1 -maxdepth 1 -print -quit) ]]; then
    echo "Image folder must be empty: $image" >&2
    exit 1
fi

programs=(beam gate-core breath-predictor bg-console tracker-in)
bins=("${programs[@]/#/build/qnx/}")
make -s "${bins[@]}"
mkdir -p -- "$image/local/exhale" "$image/local/snippets"
install -m 755 "${bins[@]}" src/rc/breath-gate.rc "$image/local/exhale"
install -m 644 src/predictor/linear.model "$image/local/exhale/predictor.model"
install -m 644 src/console/web/* "$image/local/exhale"
install -m 644 src/image/data_files.exhale "$image/local/snippets/data_files.custom"
install -m 644 src/image/post_start.exhale "$image/local/snippets/post_start.custom"
ssh-keygen -q -t ed25519 -N '' -f "$image/guest-key"
cd "$image"
mkqnximage --type=qemu --arch=x86_64 --boot-mode=qemu \
    --ssh-ident="$image/guest-key.pub" --sshd-pregen=no --noprompt
printf 'Image ready in %s\n' "$image/output"
