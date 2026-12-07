#!/bin/bash
# Download one screenshot (or any file from the card root) over PTP. No probing of files that may
# not exist: ML shows "DL '...' size err" on screen for each missing file.
# usage: ptp_getshot.sh NAME [DEST_DIR]   e.g. VRAM1.BMP (from the card root); DEST_DIR default .
# PTPCAM: ptpcam binary (default: tools/ptpcam/ptpcam of this repo). Paths without spaces.
here=$(cd "$(dirname "$0")" && pwd)
PTPCAM=${PTPCAM:-$here/../../ptpcam/ptpcam}
[ -x "$PTPCAM" ] || { echo "ptpcam not found: $PTPCAM (build tools/ptpcam, or set PTPCAM)"; exit 1; }
name=${1:?usage: ptp_getshot.sh VRAMn.BMP [DEST_DIR]}
out=${2:-.}
mkdir -p "$out"
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
timeout 60 "$PTPCAM" --chdk="download A:/$name $tmp/shot.bmp" 2>&1 | grep -v 'unsupported camera version' | tail -1
if [ -s "$tmp/shot.bmp" ]; then cp "$tmp/shot.bmp" "$out/$name"; echo "GOT A:/$name $(stat -c %s "$tmp/shot.bmp")"; else echo "not found: A:/$name"; fi
