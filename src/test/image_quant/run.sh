#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
build=$(mktemp -d "${TMPDIR:-/tmp}/msp-image-quant.XXXXXX")
trap 'rm -rf -- "$build"' EXIT HUP INT TERM
for official in OFF ON; do
    cmake -S "$root" -B "$build/$official" -G Ninja -DIMAGE_QUANT_SANITIZE=ON -DIMAGE_QUANT_OFFICIAL="$official"
    cmake --build "$build/$official" --parallel 2
    ctest --test-dir "$build/$official" --output-on-failure
done
