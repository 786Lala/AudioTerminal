#!/bin/sh
# Build MiniTune for Linux. Pass extra arguments through to make, e.g.
#   ./build.sh -j4
set -e
cd "$(dirname "$0")"
exec make "$@"
