#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/.."
: "${QNX_TARGET:?Source the QNX 8.0 kit before building}"
make qnx
make host
