#!/bin/sh
set -eu
out=build/amd64
rev=79ba990875c3c316f8cd06672896063e38f40887
archive=$out/tinycc.tar.gz
if ! test -f "$archive"; then
    curl -fsSL "https://codeload.github.com/TinyCC/tinycc/tar.gz/$rev" -o "$archive.tmp"
    mv "$archive.tmp" "$archive"
fi
echo "2f79bd82c93b3c5f6423ccc8f5865ca3c9f5068b1b72c378245cbf23644d7313  $archive" | sha256sum -c -
src=$out/mcc-source
mkdir -p "$src" "$out/sdk"
tar xzf "$archive" --strip-components=1 -C "$src"
patch -d "$src" -p1 <ports/tinycc/minixel.patch
cp ports/tinycc/config.h "$src/"
cc=${CC:-gcc}
headers=$($cc -print-file-name=include)
compile() {
    "$cc" -m64 -Os -ffreestanding -fno-pie -fno-stack-protector -ffunction-sections -fdata-sections \
        -nostdinc -isystem "$out/sysroot/include" -isystem "$headers" "$@"
}
compile -Dmain=tcc_main -c "$src/tcc.c" -o "$out/mcc-backend.o"
compile -c user/amd64/crt.S -o "$out/sdk/start.o"
compile -c user/amd64/runtime.c -o "$out/sdk/runtime.o"
ld -r "$out/sdk/start.o" "$out/sdk/runtime.o" -o "$out/sdk/crt0.o"
objcopy --strip-debug "$out/sysroot/lib/libc.a" "$out/sdk/libc.a"
objcopy --strip-debug "$("$cc" -print-libgcc-file-name)" "$out/sdk/libgcc.a"
compile -nostdlib -no-pie -Wl,--build-id=none,--gc-sections,-s,-T,user/amd64/link.ld \
    ports/tinycc/mcc.c "$out/mcc-backend.o" "$out/sdk/crt0.o" "$out/sdk/libc.a" -lgcc -o "$out/mcc.elf.new"
python3 -c 'import sys; f=open(sys.argv[1],"r+b"); f.seek(7); f.write(bytes((255,1)))' "$out/mcc.elf.new"
mv "$out/mcc.elf.new" "$out/mcc.elf"
