#!/bin/sh
# usage: render.sh <out.png> [options of tools/stand]   Draws the clouds over the test scene.
# Build tools/stand first.
root=$(cd "$(dirname "$0")/../.." && pwd); out=$1; shift
"$root/work/stand/stand.exe" -o "$out" "$@"
