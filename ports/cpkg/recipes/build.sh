#!/bin/sh
set -eu
: "${SDK_BUILD:?set SDK_BUILD to an mxports BearSSL build directory}"
: "${REPO_URL:?set REPO_URL to the immutable HTTPS asset directory}"
out=${1:?output directory required}
recipe=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
mkdir -p "$out"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
package() { python3 tools/cpkg.py build --url "$REPO_URL" --output "$out" "$@"; }
"$SDK_BUILD/kcc" -c -I libc/include "$recipe/calweek.c" -o "$tmp/calweek.o"
"$SDK_BUILD/kcc" --link "$tmp/calweek.o" "$SDK_BUILD/start.o" "$SDK_BUILD/libc.mxa" -o "$tmp/calweek"
for name in cal tsort calweek make sed sha256sum paste dc expr tar; do
    binary=${SBASE_BUILD:-build/sbase-all}/$name; notice=ports/sbase/LICENSE; deps=-; license=MIT
    case $name in
    cal) description='Print a calendar';;
    make) description='Build targets from makefiles';;
    sed) description='Edit a stream of text';;
    sha256sum) description='Compute SHA-256 file checksums';;
    paste) description='Merge corresponding lines of files';;
    dc) description='Evaluate reverse Polish calculator expressions';;
    expr) description='Evaluate integer and string expressions';;
    tar) description='Create and extract tar archives';;
    tsort) description='Topologically sort a list of pairs';;
    calweek) binary=$tmp/calweek; notice="$recipe/LICENSE"; deps='cal>=1.0.0'; license=ISC; description='Three-month calendar with Monday first';;
    esac
    package --name "$name" --version 1.0.0 --license "$license" --description "$description" --deps "$deps" --notice "$notice" --binary "$binary"
done
if [ "${DOOM_BUILD:-}" ]; then
    package --name doom --version 1.0.0 --license GPL-2.0-only --description 'Doom engine' --deps 'freedoom-wad>=0.13.0' --notice "$DOOM_BUILD/doom-license" --binary "$DOOM_BUILD/doom"
fi
if [ "${FREEDOOM:-}" ]; then
    package --data --name freedoom-wad --version 0.13.0 --license BSD-3-Clause --description 'Freedoom Phase 1 game data' --notice "$FREEDOOM/COPYING.txt" --binary "$FREEDOOM/freedoom1.wad"
fi
