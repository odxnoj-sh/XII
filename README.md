# Kinix - Kitty's minix

Kinix is a small hobby operating system i've been building from scratch.
It's mostly C and assembly, and it's not Linux or BSD. I named it after
kitty's MINIX, just to have a name that felt like a thing.

| i686 | x86_64 |
| --- | --- |
| ![boot](screenshots/boot-i686.png) | ![boot](screenshots/boot-amd64.png) |
| ![fetch](screenshots/fetch-i686.png) | ![fetch](screenshots/fetch-amd64.png) |

## Window manager

| i686 terminals | i686 orbit | x86_64 terminals | x86_64 orbit |
| --- | --- | --- | --- |
| ![wm](screenshots/wm-i686.png) | ![orbit](screenshots/wm-orbit-i686.png) | ![wm](screenshots/wm-amd64.png) | ![orbit](screenshots/wm-orbit-amd64.png) |

Run `wm` in the guest to start it. Up to four `xsh` windows that tile
automatically, `Escape` quits back to the text console, and a right-click
opens a little menu (new terminal, exit, retile, float toggle). Click a title
button to maximize/minimize/close a window, and click a minimized window's
label at the bottom to bring it back. Super+left-drag moves a window,
Super+right-drag resizes it. Pass `-a orbit` or `-a beacon` to start with
orbit/beacon tools instead of xsh windows.

### Config

`/etc/wm.conf` ships the defaults, `/home/.wmrc` overrides them. One
`key = value` per line, `#` starts a comment, and each file is limited to
1023 bytes. `wm --defaults` ignores both files, and command-line options
(`-r`, `-s`, `-w`, `-a`) win over the config. Almost everything needs a `wm`
restart to take effect; `Super+R` reloads bindings, `gap`, `master` and
`layout` live.

```ini
# /home/.wmrc
resolution = 1024x768
wallpaper = navy
gap = 2
master = 60
layout = grid
bind.super+e = launch:/bin/ed
```

- `resolution` — `640x480` (default), `1024x768`, `1280x720` or `1920x1080`
- `scale` — `auto` or `1`-`3` (`auto` = 1 below 1280px wide, otherwise 2)
- `gap` — `0`-`10`, default `2`; `master` — `40`-`70`, master window width
  percent, default `55`
- `layout` — `master` (default) or `grid`
- `wallpaper` — `black graphite slate navy teal forest wine sand`, a
  `#RRGGBB` color, or `/path` to a P6/MXW1 image (host side:
  `tools/wallpaper.py`); `wallpaper.scale` — `stretch fit fill center tile`
- `font.ui` — `bunix terminal fixedsys`; `font.terminal` — `console
  terminal fixedsys` (`console` is the default Sony Fixed console font, also
  used for the Unicode atlas; `bunix` is a legacy alias for `console`);
  `font.terminal.scale` — `auto 1 2 3`, `cursor.scale` — `1 2`
- `color.background`, `color.text`, `color.active`, `color.inactive`,
  `color.border`, `color.focus` — all `#RRGGBB`
- `startup` — absolute path of a program to run in the first window;
  `float.application` — that program's windows open floating
- `bind.super+KEY = action`, `bind.super+shift+KEY = action` — KEY is a
  letter, digit, `enter` or an arrow name. Actions: `terminal`, `close`,
  `minimize`, `maximize`, `focus-next`, `focus-prev`, `float`, `retile`,
  `reload`, `move-up/down/left/right`, `resize-up/down/left/right`, or
  `launch:/absolute/path`

### Default keybinds

| key | action |
| --- | --- |
| Super+Enter | new terminal |
| Super+Q | close window |
| Super+M | minimize window |
| Super+F | maximize / restore |
| Super+J, Super+K | next / previous window |
| Super+T | float / restore tile |
| Super+H/L/U/S | move window left/right/up/down |
| Super+Shift+H/L/U/S | resize window |
| Super+arrows | move or swap tile |
| Super+Shift+arrows | resize tile |
| Super+R | reload config bindings, gap, master and layout |
| Escape | exit wm |

`Page Up`/`Page Down` scroll the focused terminal, and `Ctrl-C` cancels the
current line (it is not job control in wm).

## What works

The i686 build has a protected-mode kernel, paging, ring-3 processes,
preemptive scheduling, fork/exec/wait, signals, pipes, PTYs, a RAM-backed VFS,
an optional writable Kinix V3 root, a native shell, KCC, a static libc SDK,
sbase utilities, RTL8139 networking, lwIP and a BearSSL HTTPS client. There's
also a window manager and a UTF-8 console. PS/2 keycodes only produce ASCII;
UTF-8 text is entered by pasting it over the serial console.

The x86_64 build is a separate kernel and userland. It has BIOS/UEFI boot,
four-level paging, NX, a preemptive scheduler, fork/exec/wait, pipes, blocking
console input, Ctrl-C job control, a VGA/GOP framebuffer console, PS/2 input,
a writable RAM-backed Kinix V3 root, disk-root support on AHCI and NVMe, and
an ELF64 userland with KCC backed by TinyCC and Picolibc. Networking, SMP and
ELF32 are not implemented there yet.

## Build

You need GNU Make, GCC, binutils, Python 3 and QEMU for the guest tests. The
i686 build does not need a 32-bit host libc.

```sh
make -j$(nproc) all
```

This gives you `dist/kinix.iso`, `dist/kinix.img` and
`dist/kinix-source.tar.gz`. If you change `libc/` or `user/kcc.c`, restage
the guest SDK with `python3 tools/mxlibc.py --stage --replace-sdk`.

For x86_64:

```sh
make -j$(nproc) amd64
```

This gives you `dist/kinix-amd64-dev.iso` and
`dist/kinix-amd64-dev.img`. The first build downloads pinned Picolibc and
TinyCC sources and needs CMake, curl, patch, GRUB, xorriso and mtools. UEFI
tests also need OVMF.

## Run

i686:

```sh
qemu-system-i386 -m 32M -cdrom dist/kinix.iso -boot d \
    -serial stdio -monitor none -nic none
```

x86_64:

```sh
qemu-system-x86_64 -m 256M -cdrom dist/kinix-amd64-dev.iso -boot d \
    -serial stdio -monitor none -nic none
```

`make run` boots i686 with a persistent `local/home.img`. For networking, add
`-nic user,model=rtl8139` and run `dhclient ether0` in the guest. `wm` starts
the graphical environment on i686 and x86_64.

To install Kinix from the live ISO, attach a hard disk, run `setup-kinix` at the
root prompt, and reboot from the disk. On a terminal it starts an installation
wizard for the hostname, root password, an optional user account and `may`
permissions; the same settings are available as command-line options for
scripted installs. The command writes the boot loader, kernel and a MINIX V3
root filesystem to the first IDE disk and removes `/bin/setup-kinix`; the
installed root has no installer. Host-side image creation with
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

Kinix uses sbase, Picolibc, TinyCC, miniz, lwIP and BearSSL. Font and
third-party notices are in [font/NOTICE](font/NOTICE), [ports/](ports) and
[vendor/lwip/COPYING](vendor/lwip/COPYING). Keep them if you redistribute
this thing.

## Special thanks to
me
