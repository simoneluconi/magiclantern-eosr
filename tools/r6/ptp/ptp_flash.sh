#!/bin/bash
# Replace ML on the camera card over PTP and verify by downloading it back.
# usage: ptp_flash.sh LOCAL_AUTOEXEC LOCAL_SYM
#   LOCAL_SYM: ML/modules/R6_190.sym from the SAME build as LOCAL_AUTOEXEC.
# The current A:/AUTOEXEC.BIN is downloaded first to $BACKUP
# (default ./AUTOEXEC.BIN.backup-DATE); nothing is uploaded if that fails.
# PTPCAM: ptpcam binary (default: tools/ptpcam/ptpcam of this repo). Paths without spaces.
set -u
[ $# -eq 2 ] || { echo "usage: $0 LOCAL_AUTOEXEC LOCAL_SYM"; exit 1; }
new_bin=$1; new_sym=$2
for f in "$new_bin" "$new_sym"; do [ -s "$f" ] || { echo "missing or empty: $f"; exit 1; }; done
here=$(cd "$(dirname "$0")" && pwd)
PTPCAM=${PTPCAM:-$here/../../ptpcam/ptpcam}
[ -x "$PTPCAM" ] || { echo "ptpcam not found: $PTPCAM (build tools/ptpcam, or set PTPCAM)"; exit 1; }
P() { timeout 60 "$PTPCAM" --chdk="$1" 2>&1 | grep -v 'unsupported camera version'; }
lsusb | grep -qi 04a9 || { echo "camera not attached"; exit 1; }
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
backup=${BACKUP:-./AUTOEXEC.BIN.backup-$(date +%Y%m%d-%H%M%S)}
# a transfer of whole 512-byte packets hangs the R6 (see ptp_putfiles.sh): checked before anything is sent
for pair in "$new_bin A:/AUTOEXEC.BIN" "$new_sym A:/ML/MODULES/R6_190.SYM"; do
  set -- $pair
  [ $(( (16 + ${#2} + $(stat -c %s "$1")) % 512 )) != 0 ] || { echo "nothing sent: the size of $1 would hang the R6, send it with ptp_putfiles.sh"; exit 3; }
done
P version
echo "== backup current autoexec.bin -> $backup"
rm -f "$backup"
P "download A:/AUTOEXEC.BIN $backup"
[ -s "$backup" ] && sha256sum "$backup" || { echo "backup failed, stopping"; exit 1; }
for pair in "$new_bin A:/AUTOEXEC.BIN" "$new_sym A:/ML/MODULES/R6_190.SYM"; do
  set -- $pair
  echo "== upload $1 -> $2"
  P "upload $1 $2"
  rm -f "$tmp/verify.bin"
  P "download $2 $tmp/verify.bin"
  if cmp -s "$1" "$tmp/verify.bin"; then
    echo "VERIFIED $(sha256sum < "$1" | cut -c1-16) $2"
  else
    echo "MISMATCH on $2"; ls -la "$tmp/verify.bin" 2>/dev/null; exit 2
  fi
done
P version
