#!/bin/sh
set -eu
out=build/amd64
grub=${GRUB_DIR:-/usr/lib/grub}
printf 'probe --set=id --part-uuid $root\nmultiboot2 /boot/kernel-amd64.elf root=$id\nload_env -f /boot/grubenv gfxpayload\nboot\n' >"$out/boot.cfg"
grub-mkimage -O i386-pc -o "$out/bios.img" -p /boot -c "$out/boot.cfg" biosdisk part_gpt minix3 multiboot2 vbe probe loadenv
grub-mkimage -O x86_64-efi -o "$out/bootx64.efi" -p '(,gpt128)/boot' -c "$out/boot.cfg" part_gpt minix3 multiboot2 efi_gop probe loadenv
cp "$grub/i386-pc/boot.img" "$out/mbr.img"
printf '\220\220' | dd of="$out/mbr.img" bs=1 seek=102 conv=notrunc 2>/dev/null
rm -f "$out/efi.img"
mformat -C -N 0 -T 2048 -h 64 -s 32 -i "$out/efi.img" ::
mmd -i "$out/efi.img" ::EFI ::EFI/BOOT
mcopy -i "$out/efi.img" "$out/bootx64.efi" ::EFI/BOOT/BOOTX64.EFI
