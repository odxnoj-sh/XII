#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
root=$PWD/build/amd64
rev=ef746a4b07128a243c6ba0980fd518abac901678
hash=88ab2f1df591271f70984759df65e48b547e1aee66d41ab016dee53ef43b26f2
mkdir -p "$root"
archive=$root/picolibc.tar.gz
if ! test -f "$archive"; then
    curl -fL --retry 2 "https://codeload.github.com/picolibc/picolibc/tar.gz/$rev" -o "$archive.tmp"
    mv "$archive.tmp" "$archive"
fi
echo "$hash  $archive" | sha256sum -c -
src=$root/picolibc-src
if ! test -f "$src/.verified-$rev"; then
    mkdir -p "$src"
    tar xzf "$archive" --strip-components=1 -C "$src"
    touch "$src/.verified-$rev"
fi
cmake -S "$src" -B "$root/picolibc" \
    -DCMAKE_TOOLCHAIN_FILE="$PWD/ports/picolibc/amd64.cmake" \
    -DCMAKE_C_FLAGS="-ffile-prefix-map=$PWD=." \
    -DCMAKE_ASM_FLAGS="-ffile-prefix-map=$PWD=." \
    -DCMAKE_INSTALL_PREFIX="$root/sysroot" -D__MB_CAPABLE=ON \
    -D__IO_LONG_LONG=ON -D__IO_WCHAR=ON -D__SINGLE_THREAD=ON
cmake --build "$root/picolibc" --parallel "${JOBS:-6}"
cmake --install "$root/picolibc"
stat_header=$root/sysroot/include/sys/stat.h
if ! grep -q '^#define UTIME_NOW' "$stat_header"; then
    cat >> "$stat_header" <<'EOF'
#ifndef UTIME_NOW
#define UTIME_NOW ((1L << 30) - 1L)
#define UTIME_OMIT ((1L << 30) - 2L)
#endif
EOF
fi
stdio_header=$root/sysroot/include/stdio.h
if ! grep -q 'renameat(int' "$stdio_header"; then
    cat >> "$stdio_header" <<'EOF'
#ifndef __XII_RENAMEAT_DECLARED
#define __XII_RENAMEAT_DECLARED 1
#ifdef __cplusplus
extern "C" {
#endif
int renameat(int, const char *, int, const char *);
#ifdef __cplusplus
}
#endif
#endif
EOF
fi
