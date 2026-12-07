#!/bin/bash
# Upload files over PTP and verify each by downloading it back.
# usage: ptp_putfiles.sh LOCAL1 CAMPATH1 [LOCAL2 CAMPATH2 ...]   e.g. opengate.mo A:/ML/MODULES/OPENGATE.MO
# PTPCAM: ptpcam binary (default: tools/ptpcam/ptpcam of this repo). Paths without spaces.
here=$(cd "$(dirname "$0")" && pwd)
PTPCAM=${PTPCAM:-$here/../../ptpcam/ptpcam}
[ -x "$PTPCAM" ] || { echo "ptpcam not found: $PTPCAM (build tools/ptpcam, or set PTPCAM)"; exit 1; }
[ $# -ge 2 ] || { echo "usage: $0 LOCAL1 CAMPATH1 [LOCAL2 CAMPATH2 ...]"; exit 1; }
P() { timeout 120 "$PTPCAM" --chdk="$1" 2>&1 | grep -v 'unsupported camera version'; }
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
while [ $# -ge 2 ]; do
  src=$1; dst=$2; shift 2
  P "upload $src $dst" >/dev/null
  rm -f "$tmp/verify.bin"
  P "download $dst $tmp/verify.bin" >/dev/null
  if cmp -s "$src" "$tmp/verify.bin"; then echo "VERIFIED $(sha256sum < "$src" | cut -c1-16) $dst"; else echo "MISMATCH $dst"; exit 2; fi
done
