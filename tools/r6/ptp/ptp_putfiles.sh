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
  [ -s "$src" ] || { echo "MISSING $src (nothing uploaded)"; exit 2; }
  # a transfer of whole 512-byte packets (16 bytes + path + file) hangs the R6: then under a name
  # one letter longer, renamed on the card
  if [ $(( (16 + ${#dst} + $(stat -c %s "$src")) % 512 )) = 0 ]; then
    P "upload $src ${dst}~" >/dev/null
    python3 "$here/camput.py" "${dst}~" "$dst" || exit 2
  else
    P "upload $src $dst" >/dev/null
  fi
  rm -f "$tmp/verify.bin"
  P "download $dst $tmp/verify.bin" >/dev/null
  if cmp -s "$src" "$tmp/verify.bin"; then echo "VERIFIED $(sha256sum < "$src" | cut -c1-16) $dst"; else echo "MISMATCH $dst"; exit 2; fi
done
