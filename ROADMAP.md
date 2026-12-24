# Roadmap

Worked through from top to bottom. A box is ticked when the code is in and its
test passes, not before.

## 1. Window manager and login

- [x] The login screen looks like the desktop of whoever logged in last
- [x] `reload` applies the whole config, not only key bindings
- [x] No fixed number of windows, menu entries or key bindings
- [x] Scrollback that grows instead of 128 lines
- [x] Copy and paste of any size
- [x] Wallpapers of any size, `img2ppm` included
- [x] Config files of any size

## 2. One copy of everything

- [x] One PS/2 keyboard and mouse driver for both kernels
- [x] One set of helpers in `user/rt.c` instead of one per program
- [x] One reader for `wm.conf`
- [x] The x86_64 C library uses the shared `libc/src` files where they match

## 3. Kernel

- [x] `fork` shares memory until somebody writes to it
- [x] x86_64: process, open file, pipe and terminal tables that grow
- [x] x86_64: 256 descriptors in one process instead of 64
- [x] i686: higher limits for processes, descriptors, terminals and arguments

## 4. Browser

No JavaScript, now or later.

- [x] POST forms
- [x] Cookies
- [x] GitHub and 4chan load and can be used, without JavaScript

## 5. Programs

- [x] `apex` and `ed` open files of any size
- [x] The i686 shell takes lines, words and variables of any size
- [x] The network comes up by itself on i686 too

## 6. USB disks

- [x] USB sticks and disks on xHCI, as an install target too

## Later

- i686 kernel tables that grow, like on x86_64
- Loops, background jobs and `NAME=value` without `export` in the i686 shell
- USB 3 hubs, and USB on i686
- Keyboard layouts and typing letters outside ASCII
- IPv6
- `mount` for more than one disk
- Settings program for `wm`
- Intel AX200 and newer wireless, 2.5 gigabit Ethernet
- Battery and sleep
- Running on a real machine, starting with the one in the hardware list
