# Regression tests

Host models, compiler checks and native QEMU tests. These are not runtime
components. Some host-model helpers also validate ports during the build.

From the repository root:

    make hosttest
    make test
    make amd64-test
    python3 tests/minixfstest.py --installer --guest
    python3 tests/test.py --network
    python3 tests/test.py --letsencrypt
    python3 tests/test.py --cpkg
    python3 tests/webtest.py
    python3 tests/kccselftest.py

QEMU is required for native tests. Host-only results are not guest results.
The x86_64 target is experimental; its tests build and boot
`dist/xii-amd64-dev.iso`.

The font atlases in `font/` are checked in. If the Sony Fixed source BDF or
the mascot changes, regenerate them with `python3 tools/genxiifont.py`
and run the framebuffer tests on both architectures. `tests/amd64fbtest.py`
inspects the actual GRUB framebuffer for glyph placement, wide-character
advance, invalid UTF-8, wrapping, scrolling and `clear`.
