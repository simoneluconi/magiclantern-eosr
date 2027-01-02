#!/bin/bash
# The programs for the tests: test/linux/build.sh <path of go> <folder/name>
# <name> never looks for a newer version of itself. <name>-0.9.0 and <name>-0.10.0 are for the update of the program.
set -e
go=$(realpath "$1")
cd "$(dirname "$0")/../.."
"$go" build -tags testdevices -o "$2" .
for v in 0.9.0 0.10.0; do "$go" build -tags testdevices -ldflags "-X main.version=$v" -o "$2-$v" .; done
