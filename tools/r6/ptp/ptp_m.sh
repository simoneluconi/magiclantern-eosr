#!/bin/bash
# Read (hex dump) camera memory over ML's CHDK PTP handler (GetMemory).
# usage: ptp_m.sh ADDR LEN [ADDR LEN ...]   e.g. ptp_m.sh 0x1000 64
# Keep LEN <= 128 KiB per read. Reading an unmapped or I/O address can hang the camera.
# PTPCAM: ptpcam binary (default: tools/ptpcam/ptpcam of this repo).
here=$(cd "$(dirname "$0")" && pwd)
PTPCAM=${PTPCAM:-$here/../../ptpcam/ptpcam}
[ -x "$PTPCAM" ] || { echo "ptpcam not found: $PTPCAM (build tools/ptpcam, or set PTPCAM)"; exit 1; }
[ $# -ge 2 ] || { echo "usage: $0 ADDR LEN [ADDR LEN ...]"; exit 1; }
while [ $# -ge 2 ]; do
  timeout 30 "$PTPCAM" --chdk="m $1 $2" 2>&1 | grep -v 'unsupported camera version'
  shift 2
done
