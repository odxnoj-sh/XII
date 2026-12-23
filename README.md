# XII - Kitty's minix

XII is a small hobby operating system i've been building from scratch.
It's mostly C and assembly, and it's not Linux or BSD. I named it after
kitty's MINIX, just to have a name that felt like a thing.

yes. we changed the logo and the name for the 4th time.

| i686 | x86_64 |
| --- | --- |
| ![boot](screenshots/boot-i686.png) | ![boot](screenshots/boot-amd64.png) |
| ![fetch](screenshots/fetch-i686.png) | ![fetch](screenshots/fetch-amd64.png) |

## Window manager

| i686 | x86_64 |
| --- | --- |
| ![wm](screenshots/wm-i686.png) | ![wm](screenshots/wm-amd64.png) |
| ![menu](screenshots/wm-menu.png) | ![hidden](screenshots/wm-hidden-menu.png) |

Run `wm` in the guest to start it. The window manager follows the rio model.
A wallpaper can be configured (see below).

Windows are created with `Super+Enter` or from the right click menu. The menu
has New, Resize, Move, Delete and Hide, followed by any hidden windows. Every
operation then asks for a window or a rectangle, like rio does: New sweeps
the new window, Resize picks a window and sweeps its new shape, the others
pick a window. Hiding keeps the window's process and terminal contents alive;
selecting its label restores it. Another mouse button or Escape cancels.

Mouse:

- Button 1 selects and focuses a window and selects text. Dragging the title
  bar moves it; dragging a border or corner resizes it.
- Button 2 opens the text menu: snarf, paste, send and scroll.
- Button 3 opens the menu. Move over an item and release to choose it.
  On a border it moves the window.
- The scroll bar works like rio's: 1 goes back, 3 forward, 2 jumps.


Keyboard: `Super+Enter` new, `Super+Q` delete, `Super+M` hide,
`Super+J`/`Super+K` next/previous, `Super+arrows` move,
`Super+Shift+arrows` resize, `Super+Shift+Q` quit.

The terminal also speaks a small client protocol for full-screen programs:
they can query the text area size (`CSI 18 t`) and cell size (`CSI 16 t`), enable SGR mouse reporting
(`CSI ? 1000 h` and `CSI ? 1006 h`), use bold, underline and reverse video, show images, and ask
for raw keys (`CSI ? 9001 h`) so Ctrl-C and Page Up/Down reach the program.
`apex`, the Acme-style full-screen editor, is such a client; run it from a
window or the console.

### Config

`/etc/wm.conf` ships the defaults, `/home/.wmrc` overrides them. One
`key = value` per line, `#` starts a comment, and each file is limited to
1023 bytes. `wm --defaults` ignores both files, and `-r`/`-s` win over
the config.

```ini
resolution = auto
scale = auto
font.ui = gallant
font.terminal = gallant
bind.super+enter = terminal
bind.super+q = close
# wallpaper = /usr/share/misc/wallpaper.ppm
# wallpaper.scale = stretch
```

- `resolution` - `auto` (default, the native size) or `WIDTHxHEIGHT`
- `scale` - `auto` or `1`-`3`
- `font.ui` - `gallant` (Sun Gallant 12x22), `sony` (Sony Fixed Bold), `bunix`,
  `terminal` or `fixedsys`
- `font.terminal`, `font.terminal.scale` - terminal bitmap font (`gallant`,
  `console`, `bunix`, `terminal` or `fixedsys`) and scale
- `wallpaper` - `none`, a named color (`black`, `graphite`, `slate`, `navy`,
  `teal`, `forest`, `wine`, `sand`), `#RRGGBB`, or an absolute PPM/MXW1 path;
  `-w` overrides it
- `wallpaper.scale` - `stretch` (default), `fit`, `fill`, `center` or `tile`
- `color.background`, `color.text`, `color.active`, `color.border` - `#RRGGBB`
- `startup` - absolute path of a program to run in the first window
- `bind.super+KEY = action` - `terminal`, `close`, `hide`, `menu`,
  `focus-next`, `focus-prev`, `move-up/down/left/right`,
  `resize-up/down/left/right`, `reload`, `quit`, or `launch:/path`

## Editor

![apex](screenshots/apex.png)

`apex` is the full-screen Acme-style editor. Its inspired by plan9's acme. Every file gets a pane with an
editable tag line and body. Tag commands are New, Cut, Paste, Snarf, Undo,
Redo, Put, Look and Del; command output opens in its own pane. The mouse
drags selections, runs selected text or tag commands with
the middle button, and opens or searches words with the right button.
Keyboard equivalents include `Ctrl-S` Put, `Ctrl-Z`/`Ctrl-Y` undo/redo,
`Ctrl-C` snarf, `Ctrl-X` cut, `Ctrl-V` paste, `Ctrl-R` rename, `Ctrl-G` help
and `Ctrl-Q` quit. It runs in a `wm` window or directly on the console.

`img2ppm` converts images into the PPM wallpapers `wm` reads. It decodes
PNG (all color types, bit depths and Adam7 interlace), baseline JPEG, GIF
(first frame) and PPM/PGM input, then scales to the wallpaper limits:

    img2ppm photo.jpg /usr/share/misc/wallpaper.ppm

## Browser

`web` runs in a `wm` window on i686 and opens [wiby.me](https://wiby.me/),
which is also its search engine. It does HTTP and verified HTTPS, text,
links, GET forms, images, a small part of CSS, history and a page cache.
There is no JavaScript and there are no cookies or POST forms. `web -d URL`
prints a page as text. See `man web`.

## Packages

`cpkg` installs signed packages over HTTPS on i686. The repository goes in
`/etc/cpkg/repos.conf`; [ports/cpkg/README.md](ports/cpkg/README.md) has the
format and explains how to build and publish one. Doom
([doomgeneric](https://github.com/ozkl/doomgeneric), compiled with KCC) and
the Freedoom data are packaged this way. It has no sound because XII has no
audio driver.

## What works

The i686 build has a protected-mode kernel, paging, ring-3 processes,
preemptive scheduling, fork/exec/wait, signals, pipes, PTYs, a RAM-backed VFS,
an optional writable XII V3 root, a native shell, KCC, a static libc SDK,
sbase utilities, RTL8139 and e1000 networking, lwIP and a BearSSL HTTPS client. There's
also a window manager and a UTF-8 console. PS/2 keycodes only produce ASCII;
UTF-8 text is entered by pasting it over the serial console.

The x86_64 build is a separate kernel and userland. It has BIOS/UEFI boot,
four-level paging, NX, a preemptive scheduler, fork/exec/wait, pipes, blocking
console input, Ctrl-C job control, a VGA/GOP framebuffer console, PS/2 and USB input,
a writable RAM-backed XII V3 root, disk-root support on AHCI and NVMe, and
an ELF64 userland with KCC backed by TinyCC and Picolibc. Networking, SMP and
ELF32 are not implemented there yet.

## Hardware

This is what the drivers cover. All of it was tested in QEMU; none of it has
been verified on a real machine.

| | i686 | x86_64 |
| --- | --- | --- |
| Boot | BIOS, CD or disk | BIOS and UEFI through GRUB |
| Disk | first IDE disk, bus-master DMA with PIO fallback | AHCI and NVMe, first disk with an XII root |
| Display | VGA text, Bochs VBE (QEMU, Bochs, VirtualBox) | VGA text, 24/32-bit linear framebuffer |
| Input | PS/2 keyboard and wheel mouse, serial | same, and USB keyboards and mice on xHCI, also behind hubs |
| Network | RTL8139, Intel 82540EM and 82574L | none |

Not supported: audio, wireless, SMP, ACPI power management, other display and
network chips, and USB devices other than keyboards and mice. x86_64 starts its
USB driver only when there is no PS/2 keyboard, or under UEFI when there is no
PS/2 mouse. OHCI, UHCI and EHCI controllers are not driven. i686 has no USB
driver and needs the BIOS to emulate a PS/2 keyboard.

## Build

You need GNU Make, GCC, binutils, Python 3 and QEMU for the guest tests. The
i686 build does not need a 32-bit host libc.

```sh
make -j$(nproc) all
```

This gives you `dist/xii.iso`, `dist/xii.img` and
`dist/xii-source.tar.gz`. If you change `libc/` or `user/kcc.c`, restage
the guest SDK with `python3 tools/mxlibc.py --stage --replace-sdk`.

For x86_64:

```sh
make -j$(nproc) amd64
```

This gives you `dist/xii-amd64-dev.iso` and
`dist/xii-amd64-dev.img`. The first build downloads pinned Picolibc and
TinyCC sources and needs CMake, curl, patch, GRUB, xorriso and mtools. UEFI
tests also need OVMF.

## Run

i686:

```sh
qemu-system-i386 -m 32M -cdrom dist/xii.iso -boot d \
    -serial stdio -monitor none -nic none
```

x86_64:

```sh
qemu-system-x86_64 -m 256M -cdrom dist/xii-amd64-dev.iso -boot d \
    -serial stdio -monitor none -nic none
```

`make run` boots i686 with a persistent `local/home.img`. For networking, add
`-nic user,model=rtl8139` and run `dhclient ether0` in the guest. `wm` starts
the graphical environment on i686 and x86_64.

To install XII from the live ISO, attach a hard disk, run `setup-xii` at the
root prompt, and reboot from the disk. On a terminal it starts an installation
wizard for the hostname, root password, an optional user account and `may`
permissions; the same settings are available as command-line options for
scripted installs. The command writes the boot loader, kernel and a MINIX V3
root filesystem to the first IDE disk. Host-side image creation with
`tools/install.py` produces the same kind of bootable disk from `build/`.

## Project structure

- `kernel/` — i686 kernel (fs, VFS, scheduler, display, storage)
- `kernel/amd64/` — x86_64 kernel
- `user/` — i686 userland (shell, WM, tools)
- `user/amd64/` — x86_64 userland
- `libc/` — host-side KCC SDK sources
- `tools/` — build, ISO, installer and screenshot tooling
- `root/` — files installed into the disk root
- `tests/` — host and QEMU test suites

## Tests

```sh
make test
make amd64-test
```

`make hosttest` runs the host-side checks. See [tests/README.md](tests/README.md)
for the rest.

## Credits

XII uses sbase, Picolibc, TinyCC, miniz, lwIP and BearSSL. Font and
third-party notices are in [font/NOTICE](font/NOTICE), [ports/](ports) and
[vendor/lwip/COPYING](vendor/lwip/COPYING). Keep them if you redistribute
this thing.

The root certificates in `root/etc/ca.der` are the Mozilla set (MPL-2.0) from
Debian's `ca-certificates` 20250419, converted with `tools/ca.py`.

## Special thanks to
me
