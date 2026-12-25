# Regression tests

Host models, compiler checks and native QEMU tests. These are not runtime
components. Some host-model helpers also validate ports during the build.

From the repository root:

    make hosttest
    make amd64-test
    make test
    python3 tests/packagestest.py
    python3 tests/minixfstest.py --installer --guest
    python3 tests/test.py --network
    python3 tests/test.py --letsencrypt
    python3 tests/test.py --cpkg
    python3 tests/webtest.py
    python3 tests/kccselftest.py

QEMU is required for native tests. Host-only results are not guest results.
`make amd64-test` covers x86_64 and boots `dist/xii-amd64-dev.iso`; `make test`
runs it and the i686 suite. `tests/packagestest.py` installs, runs and removes
the packages that `python3 tools/packages.py` built.

`tests/logintest.py` installs both systems with the login screen and logs in
through the keyboard. `tests/bootkeystest.py` presses keys and moves the mouse
while they boot. `tests/keepalivetest.py` runs the page fetcher of the
browser against a local server on the host, and `tests/webguesttest.py` signs in
to one with `web` in both guests. `tests/amd64usbtest.py` plugs USB keyboards,
hubs and disks in and out. `tests/amd64cpkgtest.py` installs, upgrades and
removes sixteen packages at a time from a server that redirects, damages and
loses some of them.

`tests/callstest.py` works the files behind the 12 system calls by hand from
the shell, and checks that a set-user program does not take orders from them,
that sleeps are exact and that nothing needs a free descriptor.

`tests/copycattest.py` saves running programs, cuts the power, wakes them, and
feeds the kernel damaged copies. `tests/livestest.py` does the same to windows
and to the whole desktop.

`tests/amd64wifitest.py` runs the wireless driver against `tests/wificard.py`,
a model of an Intel 9260 and three access points that QEMU reaches through its
PCI proxy device. `tests/amd64powertest.py` kills guests while they write and
checks the disk after each boot. `tests/audiotest.py` needs ffmpeg for MP3, Ogg
and FLAC and a QEMU with SDL audio for recording; it says what it skips.

The font atlases in `font/` are checked in. If the Sony Fixed source BDF or
the mascot changes, regenerate them with `python3 tools/genxiifont.py`
and run the framebuffer tests on both architectures. `tests/amd64fbtest.py`
inspects the actual GRUB framebuffer for glyph placement, wide-character
advance, invalid UTF-8, wrapping, scrolling and `clear`.
