# cpkg repository protocol

An enabled entry in `/etc/cpkg/repos.conf` has the following form:

    on|stable|https://packages.example.org/stable/index|release
    off|testing|https://packages.example.org/testing/index|testing

The optional fifth field is a static IPv4 address for that repository and its
assets. HTTPS still checks the URL hostname. Names start with a lowercase
letter and contain up to 24 lowercase letters, digits or hyphens. Blank lines
and lines starting with # are ignored. Configuration, keys, the database and
their directories must belong to root and prohibit group and other writes.

Install the trusted RSA-2048 public modulus as 256 big-endian bytes in
`/etc/cpkg/keys/release`. The exponent is 65537. Provision it through the
system image or an independently authenticated administrator channel. To
rotate, provision the new key locally, change the key field, and publish a
higher sequence under the same repository name. A new repository name starts
a separate sequence history. Protect the local database and its backups.

The index is a 256-byte RSA PKCS#1 v1.5 SHA-256 signature followed by the
exact ASCII bytes it signs. The first line is `CPKG1|repository|sequence`.
Each subsequent line contains the following fields, separated by | and
terminated by LF:

    name|version|revision|arch|minabi|deps|license|description|size|archive-sha256|payload-sha256|https-url

The architecture is `i686` or `x86_64` for a program and `any` for a data file.
The client ignores programs for the other architecture, so one index can list
both.

Versions have three unsigned decimal components. Compare major, minor, patch,
then revision numerically. Dependencies are comma-separated `name>=x.y.z`
constraints or a single hyphen. Highest version wins. Equal versions use
configuration order, then index order. Reusing a sequence requires the same
signed bytes. Each repository advances independently. Trusting a repository
authorizes it to supply native executables with the caller's privileges.

An .cpkg is one zlib stream containing a ustar archive. There are four regular
members, in order: META (the first eight index fields followed by LF), LICENSE,
MANIFEST (payload hash, space, relative payload pathname, LF), and
`usr/local/bin/name` or, for data, `usr/local/share/name`. Include the tar end
blocks. A package holds one file. The client chooses the destination from the
validated name. It rejects other entry types, additional entries and base
command conflicts. Limits are 16 MiB compressed, 32 MiB expanded, 16 MiB per
x86_64 program, 2 MiB per i686 program, 256 KiB per signed index and 511 bytes per record. Archives are
unpacked as a stream, so their size is bounded by the disk, not by memory. Catalog and inventory entries are
allocated as they are read rather than capped at a fixed count.

License texts for installed packages are kept in /var/db/cpkg/.license-NAME.
The record of the version a package replaced is kept in .old-NAME; rollback
installs it again from the cache or its original URL, so keep old assets
published.
On startup cpkg renames legacy /etc/mxp, /var/db/mxp and /var/cache/mxp
directories to their cpkg equivalents; that migration requires root.
The database records manual and automatic installs. A hard link records the
identity of each managed executable. Installation stages files on the root
filesystem. A per-package intent makes rename and unlink operations replayable
by the next modifying command. A command downloads and unpacks every package
it needs before it installs the first one, then commits them one at a time,
dependencies first. A process interruption can leave staged files and already
installed dependencies.
The next modifying command finishes any committed intent. Use cpkg clean to
remove unused staging files. Keep /var/db/cpkg and /usr/local on the same
filesystem.

## Build and publish

The client and the recipes live here, signed indexes and binary assets in
[xii-packages](https://github.com/odxnoj-sh/xii-packages). The i686 samples are
in recipes/. The sbase programs use the revision and
license in ports/sbase/UPSTREAM.json and ports/sbase/LICENSE.

The x86_64 packages are described in ports/packages/packages.toml: a source
with its URL, hash, version and license, and the programs built from it. After
`make amd64`,

    python3 tools/packages.py --url https://github.com/OWNER/xii-packages/releases/download/x86_64-2
    python3 tests/packagestest.py

downloads the sources, writes the assets to build/packages/assets and their
records to build/packages/records, then installs, runs and removes every
package in a guest. Name packages to do only those. The upstream archives
stay in build/packages/archives; publish them and ports/packages next to
binaries under the GPL.

One index serves both architectures. To keep the i686 packages that are
already published, append their records before signing with a higher sequence:

    curl -sL https://github.com/OWNER/xii-packages/releases/latest/download/index2 | grep -a '|i686|' >>build/packages/records
    python3 tools/cpkg.py sign stable SEQUENCE build/packages/records /private/release.pem build/packages/index

For the i686 samples in recipes/, build the isolated sbase programs with
`python3 tools/mxports.py --all --output-dir build/sbase-all`. Set SDK_BUILD
to an existing KCC BearSSL build directory containing kcc, start.o and
libc.mxa. Rebuild the client along with httpsget using
`python3 tools/mxports.py --only bearssl --bearssl-archive /path/to/bearssl-0.6.tar.gz`
and use the printed build directory as SDK_BUILD.

    export SDK_BUILD=/absolute/path/to/build/ports/bearssl-BUILD
    export REPO_URL=https://github.com/OWNER/xii-packages/releases/download/assets-1
    mkdir -p build/recipes
    export DOOM_BUILD=/absolute/path/to/build/ports/doom-BUILD
    export FREEDOOM=/absolute/path/to/freedoom-0.13.0
    sh ports/cpkg/recipes/build.sh build/recipes >build/recipes/records
    python3 tools/cpkg.py sign stable 1 build/recipes/records /private/release.pem build/recipes/index

DOOM_BUILD and FREEDOOM are optional. The first comes from
`python3 tools/mxports.py --only doom --doom-archive /path/to/doomgeneric.tar.gz`,
the second is the unpacked Freedoom release. Doom is GPL-2.0: publish the
doomgeneric archive and ports/doom next to the binary.

Keep the signing key outside all repositories. For a new repository the
administrator can generate and export the key as follows:

    umask 077
    openssl genrsa -out /private/release.pem 2048
    openssl rsa -in /private/release.pem -modulus -noout | cut -d= -f2 | xxd -r -p >release.pub

Upload hash-named .cpkg files first, then publish the index. Never replace an
existing package asset. One GitHub layout uses a versioned release for assets
and its index, with the configured index URL ending in
`/releases/latest/download/index2`. Systems older than 0.2 read the asset
`index` and cannot run newer x86_64 programs: copy it to every new release
unchanged. Example commands for an authorized publisher:

    cp build/packages/index index2
    gh release create assets-1 build/packages/assets/*.cpkg index index2 --repo OWNER/xii-packages --title 'Repository sequence 1'

A static HTTPS server can serve precisely the same files. Publish a new index
on that server by renaming it into place after uploading its assets.

## Verification

From the OS tree with SDK_BUILD set, run:

    make -j4 iso diskboot
    CPKG_RAM=16 python3 tests/test.py --cpkg
    make test

The package test installs a fresh disk image, provisions a temporary CA and
repository key, and serves packages over local HTTPS. It exercises explicit
and automatic installs, data packages, offline files, upgrades, rollback, removal, interruption,
reboot recovery, resource exhaustion and rejection of invalid packages. Its
private keys and disk image are temporary. `tests/amd64cpkgtest.py` covers
several packages at a time on x86_64: parallel downloads through redirects,
damaged and missing archives, and Ctrl-C. Run the package test with
`CPKG_RAM=16`; the 8 MiB shell and graphical tests do not run cpkg.
