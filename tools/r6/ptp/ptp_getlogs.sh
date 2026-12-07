#!/bin/bash
# Download named files from A:/ML/LOGS over PTP into a local folder.
# usage: ptp_getlogs.sh DEST_DIR NAME1 [NAME2 ...]   e.g. ptp_getlogs.sh ./logs OPENGATE.LOG OGASSERT.BIN
# PTPCAM: ptpcam binary (default: tools/ptpcam/ptpcam of this repo). Paths without spaces.
here=$(cd "$(dirname "$0")" && pwd)
PTPCAM=${PTPCAM:-$here/../../ptpcam/ptpcam}
[ -x "$PTPCAM" ] || { echo "ptpcam not found: $PTPCAM (build tools/ptpcam, or set PTPCAM)"; exit 1; }
[ $# -ge 2 ] || { echo "usage: $0 DEST_DIR NAME1 [NAME2 ...]"; exit 1; }
dest=$1; shift
mkdir -p "$dest"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
for n in "$@"; do
  rm -f "$tmp/$n"
  timeout 60 "$PTPCAM" --chdk="download A:/ML/LOGS/$n $tmp/$n" 2>&1 | grep -v 'unsupported camera version' > /dev/null
  if [ -s "$tmp/$n" ]; then
    cp "$tmp/$n" "$dest/$n"
    echo "GOT $n $(stat -c %s "$dest/$n") bytes $(sha256sum < "$dest/$n" | cut -c1-16)"
  else
    echo "MISSING $n"
  fi
done
