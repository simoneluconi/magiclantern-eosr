#!/bin/bash
# All tests on Linux. Run as root (WSL: wsl -u root), which is needed for loop devices of image files it makes:
#   test/linux/run.sh <path of go> <folder with the release zips> <normal user> [name of one test ...]
# The unit tests and the app run as the normal user.
set -e
go=$1 zips=$(realpath "$2") user=$3
shift 3
cd "$(dirname "$0")/../.."
out=$(mktemp -d /tmp/mli-build.XXXX)
chown "$user" "$out"
trap 'rm -rf "$out"' EXIT
as() { runuser -u "$user" -- env PATH="$(dirname "$go"):/usr/sbin:/usr/bin:/bin" "$@"; }
as "$go" build -tags testdevices -o "$out/test" .
as "$go" build -trimpath -o "$out/release" .
unit=
if [ $# = 0 ]; then
  (
    set -e
    as "$go" vet ./...
    as "$go" test ./...
    as env MLI_TEST_ZIPS="$zips" "$go" test ./internal/cardfiles ./internal/mlfiles
  ) >"$out/unit.log" 2>&1 &
  unit=$!
fi
e2e() { python3 -B test/linux/e2e.py "$out/test" "$zips" testdata/edit_card_flags.py "$(id -u "$user")" "$@"; }
[ $# != 0 ] || set -- $(e2e --list)
# every test has loop devices and folders of its own: five at a time
export -f e2e
export out zips user
bad=0
printf '%s\n' "$@" | xargs -P 5 -I{} bash -c 'if e2e {} >"$out/{}.log" 2>&1; then echo "ok   {} $(grep -o "ok, .*" "$out/{}.log")"; else echo "FAIL {}"; cat "$out/{}.log"; exit 1; fi' || bad=1
if [ -n "$unit" ]; then
  wait "$unit" && echo "ok   unit tests" || { echo "FAIL unit tests"; cat "$out/unit.log"; bad=1; }
fi
[ $bad = 0 ] && echo ALL OK
exit $bad
