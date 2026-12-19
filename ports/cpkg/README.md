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

    name|version|revision|i686|minabi|deps|license|description|size|archive-sha256|executable-sha256|https-url

Versions have three unsigned decimal components. Compare major, minor, patch,
then revision numerically. Dependencies are comma-separated `name>=x.y.z`
constraints or a single hyphen. Highest version wins. Equal versions use
configuration order, then index order. Reusing a sequence requires the same
signed bytes. Each repository advances independently. Trusting a repository
authorizes it to supply native executables with the caller's privileges.

An .cpkg is one zlib stream containing a ustar archive. There are four regular
members, in order: META (the first eight index fields followed by LF), LICENSE,
MANIFEST (executable hash, space, relative payload pathname, LF), and
`usr/local/bin/name`. Include the tar end blocks. The initial format supports
one executable per package. The client chooses the destination from the
validated name. It rejects other entry types, additional entries and base
command conflicts. Limits are 1 MiB compressed, 2 MiB expanded, 256 KiB per
signed index and 511 bytes per record. Catalog and inventory entries are
allocated as they are read rather than capped at a fixed count.

License texts for installed packages are kept in /var/db/cpkg/.license-NAME.
On startup cpkg renames legacy /etc/mxp, /var/db/mxp and /var/cache/mxp
directories to their cpkg equivalents; that migration requires root.
The database records manual and automatic installs. A hard link records the
identity of each managed executable. Installation stages files on the root
filesystem. A per-package intent makes rename and unlink operations replayable
by the next modifying command. Dependencies commit individually. A process
interruption can leave staged files and already installed dependencies.
MINIX V3 has no journal. The next modifying command finishes any committed intent. Use cpkg clean to
remove unused staging files. A power loss during a filesystem metadata write may
require offline repair. Keep /var/db/cpkg and /usr/local on the same filesystem.

## Build and publish

Keep the client in minixel, recipes and license references in minixel-ports,
and signed indexes and binary assets in minixel-packages. Sample recipes live
in recipes/ here for local builds. The sbase programs use the revision and
license in ports/sbase/UPSTREAM.json and ports/sbase/LICENSE.

From the OS tree, build the isolated sbase programs with
`python3 tools/@CPKGORT@.py --all --output-dir build/sbase-all`. Set SDK_BUILD
to an existing KCC BearSSL build directory containing kcc, start.o and
libc.mxa. Rebuild the client along with httpsget using
`python3 tools/@CPKGORT@.py --only bearssl --bearssl-archive /path/to/bearssl-0.6.tar.gz`
and use the printed build directory as SDK_BUILD.

    export SDK_BUILD=/absolute/path/to/build/ports/bearssl-BUILD
    export REPO_URL=https://github.com/OWNER/minixel-packages/releases/download/assets-1
    mkdir -p build/packages
    sh ports/cpkg/recipes/build.sh build/packages >build/packages/records
    python3 tools/cpkg.py sign stable 1 build/packages/records /private/release.pem build/packages/index

Keep the signing key outside all repositories. For a new repository the
administrator can generate and export the key as follows:

    umask 077
    openssl genrsa -out /private/release.pem 2048
    openssl rsa -in /private/release.pem -modulus -noout | cut -d= -f2 | xxd -r -p >release.pub

Upload hash-named .cpkg files first, then publish the index. Never replace an
existing package asset. One GitHub layout uses a versioned release for assets
and its index, with the configured index URL ending in
`/releases/latest/download/index`. Example commands for an authorized publisher:

    gh release create assets-1 build/packages/*.cpkg build/packages/index --repo OWNER/minixel-packages --title 'Repository sequence 1'

A static HTTPS server can serve precisely the same files. Publish a new index
on that server by renaming it into place after uploading its assets.

## Verification

From the OS tree with SDK_BUILD set, run:

    make -j4 iso diskboot
    CPKG_RAM=16 python3 tests/test.py --cpkg
    make test

The package test installs a fresh disk image, provisions a temporary CA and
repository key, and serves packages over local HTTPS. It exercises explicit
and automatic installs, offline files, upgrades, removal, interruption,
reboot recovery, resource exhaustion and rejection of invalid packages. Its
private keys and disk image are temporary. Run the package test with
`CPKG_RAM=16`; the 8 MiB shell and graphical tests do not run cpkg.
