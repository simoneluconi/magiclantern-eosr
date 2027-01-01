#!/bin/sh
# Builds site/engine.wasm. Needs clang with the WebAssembly target and lld, or Zig:
#   CC="python3 -m ziglang cc" ./build.sh     (pip install ziglang)
set -e
cd "$(dirname "$0")"
${CC:-clang} --target=wasm32-freestanding -std=c11 -O3 -msimd128 -mbulk-memory -ffreestanding -nostdlib \
    -fno-math-errno -ffp-contract=off -fno-sanitize=all -Wall -Ips_core \
    -Wl,--no-entry -Wl,--export-memory -Wl,--max-memory=1073741824 -Wl,-z,stack-size=262144 -Wl,--strip-all \
    -o ../site/engine.wasm engine.c ps_core/ps_align.c ps_core/ps_common.c ps_core/ps_merge.c
ls -l ../site/engine.wasm
