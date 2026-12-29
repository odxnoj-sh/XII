#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
out=build/amd64
cc=${CC:-gcc}
headers=$($cc -print-file-name=include)
fetch() {
    if ! test -f "$out/$1"; then
        curl -fsSL --retry 2 "$2" -o "$out/$1.tmp"
        mv "$out/$1.tmp" "$out/$1"
    fi
    echo "$3  $out/$1" | sha256sum -c -
}
compile() {
    "$cc" -m64 -Os -ffreestanding -fno-pie -fno-stack-protector -ffunction-sections -fdata-sections \
        -ffile-prefix-map="$PWD"=. -nostdinc -isystem "$out/sysroot/include" -isystem "$headers" "$@"
}
program() {
    name=$1
    shift
    compile -nostdlib -no-pie -Wl,--build-id=none,--gc-sections,-s,-T,libc/src/link.ld \
        "$out/sdk/crt0.o" "$@" "$out/sdk/libc.a" -lgcc -o "$out/$name.elf.new"
    python3 -c 'import sys; f=open(sys.argv[1],"r+b"); f.seek(7); f.write(bytes((255,2)))' "$out/$name.elf.new"
    mv "$out/$name.elf.new" "$out/$name.elf"
}
fetch bearssl.tar.gz https://bearssl.org/bearssl-0.6.tar.gz \
    6705bba1714961b41a728dfc5debbe348d2966c117649392f8c8139efc83ff14
ssl=$out/bearssl
if ! test -f "$ssl/libbearssl.a"; then
    rm -rf "$ssl"
    mkdir -p "$ssl/objects"
    tar xzf "$out/bearssl.tar.gz" --strip-components=1 -C "$ssl"
    find "$ssl/src" -name '*.c' | while read -r file; do
        compile -I "$ssl/inc" -I "$ssl/src" -DBR_USE_UNIX_TIME=1 -c "$file" -o "$ssl/objects/$(basename "$file" .c).o"
    done
    ar rcs "$ssl/libbearssl.a" "$ssl"/objects/*.o
fi
fetch miniz.tar.gz https://codeload.github.com/richgel999/miniz/tar.gz/293d4db1b7d0ffee9756d035b9ac6f7431ef8492 \
    27d99216e9127d1678085639f3059f6907a02c044e8a38392a39f96163ddbbf0
mz=$out/miniz
rm -rf "$mz"
mkdir -p "$mz"
tar xzf "$out/miniz.tar.gz" --strip-components=1 -C "$mz"
echo '#define MINIZ_EXPORT' >"$mz/miniz_export.h"
program httpsget -I "$ssl/inc" -I "$mz" -DMINIZ_NO_ARCHIVE_APIS -DMINIZ_NO_STDIO -DMINIZ_NO_TIME \
    "$mz/miniz.c" "$mz/miniz_tdef.c" "$mz/miniz_tinfl.c" ports/bearssl/httpsget.c "$ssl/libbearssl.a"
program wifi -I "$ssl/inc" -I "$ssl/src" ports/bearssl/wifi.c "$ssl/libbearssl.a"
program catflap -Wall -Wextra -I "$ssl/inc" -I "$ssl/src" ports/bearssl/catflap.c "$ssl/libbearssl.a"
program cpkg -I "$ssl/inc" ports/cpkg/cpkg.c "$ssl/libbearssl.a"
program mz -I "$mz" -DMINIZ_NO_ARCHIVE_APIS -DMINIZ_NO_STDIO -DMINIZ_NO_TIME \
    "$mz/miniz.c" "$mz/miniz_tdef.c" "$mz/miniz_tinfl.c" ports/miniz/mz.c
fetch oksh.tar.gz https://codeload.github.com/ibara/oksh/tar.gz/refs/tags/oksh-7.6 \
    159fb914694d6f14d23eb87ecb551b42d4356907820e5cc1cc8c327dc5c24c6a
ksh=$out/oksh
rm -rf "$ksh"
mkdir -p "$ksh"
tar xzf "$out/oksh.tar.gz" --strip-components=1 -C "$ksh"
patch -d "$ksh" -p1 <ports/oksh/xii.patch
cp ports/oksh/pconfig.h "$ksh/"
sed -i '1i #include "pconfig.h"' "$ksh"/*.c
program sh -w -fpermissive -U__linux__ -I "$ksh" "$ksh"/*.c
dr=https://raw.githubusercontent.com/mackron/dr_libs/dfbebc36e7a17a0f9511798c1bd77d96f0e74413
fetch dr_flac.h $dr/dr_flac.h bd569c910a7c465e481fd50af84e2871e81e2154e30ac510d98f953cc0d5a546
fetch dr_mp3.h $dr/dr_mp3.h bd539c0cafee96a73b6075607aa3caae375ca1eda7eeb8479b87b33b16212570
fetch stb_vorbis.c https://raw.githubusercontent.com/nothings/stb/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_vorbis.c \
    97a8febc738e6a29fafc8d8bc557c7f17ad3db7ba6544485f59395cc6008b764
compile -w -I "$out" -c ports/play/decode.c -o "$out/decode.o"
fetch simplewebp.h https://raw.githubusercontent.com/MikuAuahDark/simplewebp/2b1eb0bc747c3aa2e0a53f403f97651e431d19d2/simplewebp.h \
    f0931b3017d50d2f738e7d2143d4b19fa22f69be348138653c5b05736cc65b23
svg=https://raw.githubusercontent.com/memononen/nanosvg/239e102ec2c691f2902e20ace2ed36ee4a35cfe6/src
fetch nanosvg.h $svg/nanosvg.h e34fd5d084be106cea972d19ce5d27fd96d17ba89f8d06bdceee058420c8b2b0
fetch nanosvgrast.h $svg/nanosvgrast.h 79a9c5f4db19debf9f3a648a1589e96d92854f245a5cb4f3d823f263785234d8
compile -w -I "$out" -c ports/img2ppm/decode.c -o "$out/picture.o"
