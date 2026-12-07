#!/bin/bash
# Download a file from the camera over ML's CHDK PTP handler, from one or more card drives.
# usage: ptp_dl.sh REMOTE_PATH_WITHOUT_DRIVE [DRIVES...]   e.g. ML/SETTINGS/magic.cfg A
#   DRIVES default to A (the ML card). Saved as $OUT/ptp_dl_DRIVE_NAME (OUT default /tmp);
#   the first 5 lines are printed.
# PTPCAM: ptpcam binary (default: tools/ptpcam/ptpcam of this repo). Paths without spaces.
here=$(cd "$(dirname "$0")" && pwd)
PTPCAM=${PTPCAM:-$here/../../ptpcam/ptpcam}
[ -x "$PTPCAM" ] || { echo "ptpcam not found: $PTPCAM (build tools/ptpcam, or set PTPCAM)"; exit 1; }
rel=${1:?usage: ptp_dl.sh REMOTE_PATH_WITHOUT_DRIVE [DRIVES...]}; shift
drives=("$@"); [ $# -eq 0 ] && drives=(A)
OUT=${OUT:-/tmp}
for d in "${drives[@]}"; do
  out=$OUT/ptp_dl_${d}_$(basename "$rel")
  rm -f "$out"
  echo "== $d:/$rel"
  timeout 30 "$PTPCAM" --chdk="download $d:/$rel $out" 2>&1 | grep -v 'unsupported camera version'
  if [ -s "$out" ]; then ls -la "$out"; head -5 "$out"; fi
done
