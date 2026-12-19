#!/bin/sh
set -eu
: "${SDK_BUILD:?set SDK_BUILD to an mxports BearSSL build directory}"
: "${REPO_URL:?set REPO_URL to the immutable HTTPS asset directory}"
out=${1:?output directory required}
recipe=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
mkdir -p "$out"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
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
    python3 tools/cpkg.py build --name "$name" --version 1.0.0 --license "$license" --description "$description" --deps "$deps" --url "$REPO_URL" --notice "$notice" --binary "$binary" --output "$out"
done
