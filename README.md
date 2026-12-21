# Kinix - Kitty's minix

Kinix is a small hobby operating system i've been building from scratch.
It's mostly C and assembly, and it's not Linux or BSD. I named it after
kitty's MINIX, just to have a name that felt like a thing.

| i686 | x86_64 |
| --- | --- |
| ![boot](screenshots/boot-i686.png) | ![boot](screenshots/boot-amd64.png) |
| ![fetch](screenshots/fetch-i686.png) | ![fetch](screenshots/fetch-amd64.png) |

## Window manager

| i686 | x86_64 |
| --- | --- |
| ![wm](screenshots/wm-i686.png) | ![wm](screenshots/wm-amd64.png) |
| ![menu](screenshots/wm-menu.png) | ![hidden](screenshots/wm-hidden-menu.png) |

Acme file windows:

| file | selection | output |
| --- | --- | --- |
| ![file](screenshots/wm-acme-file.png) | ![selection](screenshots/wm-acme-select.png) | ![output](screenshots/wm-acme-output.png) |

Run `wm` in the guest to start it. The window manager puts rio-style
overlapping monochrome windows on an empty desktop, with no taskbar, dock,
launcher or wallpaper. Every window has a thin black border and a compact
title bar. The active window gets a doubled black border and an inverted
title; inactive windows stay thin and plain. Below the title bar each window
has an Acme tag line with its name and commands.

File windows are editable text buffers opened by right-clicking a filename
word (relative names resolve against the window's directory, and `file:line`
is accepted), or created empty with `New`. The tag line offers New, Cut,
Paste, Snarf, Undo, Redo, Put, Look and Del. `Put` saves through a temporary
file in the same directory. Click to place the cursor or drag to select;
typing, Enter, Backspace/Delete, arrows, Home/End and PageUp/PageDown edit the
buffer, with Ctrl+A/E/K/U/W line editing, Ctrl+C snarf, Ctrl+X cut, Ctrl+V
paste, Ctrl+S put, Ctrl+Z undo and Ctrl+Y redo.

Middle-clicking selected text, or the word under the cursor, executes it. In
a file or output window it runs `/bin/sh -c` in the window's directory and
shows the output in a new output window; in a terminal window it is sent to
the shell's input. Right-clicking a word in a file or terminal does Look,
selecting the next match in that window, or opens the word if it names a
regular file; right-clicking the title bar or desktop opens the legacy menu.
Terminal windows carry New,
Paste, Snarf, Look and Del on their tag line; output windows carry New,
Snarf, Look and Del.

Windows are also created with `Super+Enter` or from the button-3 menu, which
opens a terminal. The menu has New, Resize, Move, Delete and Hide, followed
by any hidden windows. Hiding keeps the window's process and terminal
contents alive; selecting its label restores it. Deleting closes the
process. New, Resize and Move enter an explicit rectangle-selection state; a
second mouse button or Escape cancels and restores the previous geometry.

Mouse:

- Button 1 selects and focuses a window, places the cursor or selects text.
  Dragging the title bar moves a window; dragging a border or corner resizes
  it.
- Button 2 executes the selected text or word under the cursor.
- Button 3 opens the legacy menu on the desktop or title bar; in the body or
  tag line it does Look, or opens a regular file.

The pointer is a small monochrome kitty paw with a contrasting outline.
Move and resize states add a compact marker but keep the paw; New switches
to a crosshair.

Keyboard: `Super+Enter` new, `Super+Q` delete, `Super+H` hide,
`Super+J`/`Super+K` next/previous, `Super+arrows` move,
`Super+Shift+arrows` resize, `Super+Shift+Q` quit.

### Config

`/etc/wm.conf` ships the defaults, `/home/.wmrc` overrides them. One
`key = value` per line, `#` starts a comment, and each file is limited to
1023 bytes. `wm --defaults` ignores both files, and `-r`/`-s` win over
the config.

```ini
resolution = 640x480
scale = auto
font.ui = sony
font.terminal = console
bind.super+enter = terminal
bind.super+q = close
```

- `resolution` - `640x480` (default), `1024x768`, `1280x720` or `1920x1080`
- `scale` - `auto` or `1`-`3`
- `font.ui` - `sony` (default, Sony Fixed Bold), `bunix`, `terminal` or `fixedsys`
- `font.terminal`, `font.terminal.scale` - terminal bitmap font and scale
- `startup` - absolute path of a program to run in the first window
- `bind.super+KEY = action` - `terminal`, `close`, `hide`, `menu`,
  `focus-next`, `focus-prev`, `move-up/down/left/right`,
  `resize-up/down/left/right`, `reload`, `quit`, or `launch:/path`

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
