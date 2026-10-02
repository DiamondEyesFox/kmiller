# KMiller Install / Uninstall / Rollback

This document is intentionally conservative. KMiller is a file manager; install flows should be boring, reversible, and explicit.

## Private verified staging packet (no installation)

```bash
tools/build_release.sh "$PWD" 5.25.5-rc4
```

This freezes the current source into a unique packet, builds the export, runs CTest and headless QA, and stages a prefix-aware install. It never invokes sudo, replaces a launcher, tags, or publishes. Successful automated gates are not visual acceptance or release approval. Failed packets remain available for diagnosis and do not receive the completion marker.

## Optional user-local trial launcher (explicit approval required)

Use this for Cody-local testing and release-candidate validation. It does not require root and does not mutate desktop portal routing.

```bash
cd /mnt/steamssd/Documents/Development/kmiller
cmake -B build -DCMAKE_BUILD_TYPE=Release -DKMILLER_VERSION=5.25.5-rc4
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
tools/qa_headless.sh build/kmiller

stamp=$(date +%Y%m%d-%H%M%S)
mkdir -p "$HOME/.local/bin"
if [ -x "$HOME/.local/bin/kmiller" ]; then
  cp -a "$HOME/.local/bin/kmiller" "$HOME/.local/bin/kmiller.backup-$stamp"
fi
install -m 0755 build/kmiller "$HOME/.local/bin/kmiller"
"$HOME/.local/bin/kmiller" --version
ldd "$HOME/.local/bin/kmiller" | grep 'not found' && exit 1 || true
```

Rollback from a user-local trial install:

```bash
# Replace BACKUP with the exact backup path printed/recorded before install.
install -m 0755 BACKUP "$HOME/.local/bin/kmiller"
"$HOME/.local/bin/kmiller" --version
ldd "$HOME/.local/bin/kmiller" | grep 'not found' && exit 1 || true
```

## Prefix-aware install

The CMake install target is now prefix-aware. By default it installs:

- binary: `${CMAKE_INSTALL_PREFIX}/bin/kmiller`
- desktop entry: `${CMAKE_INSTALL_PREFIX}/share/applications/kmiller.desktop`
- docs: `${CMAKE_INSTALL_PREFIX}/share/doc/KMiller/`

Example staging install:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DKMILLER_VERSION=5.25.5-rc4 -DCMAKE_INSTALL_PREFIX=/usr/local
cmake --build build --parallel 4
DESTDIR="$PWD/stage" cmake --install build
find stage -type f -o -type l
```

Example real system install (approval required on Cody's machine):

```bash
sudo cmake --install build
```

Uninstall for prefix-aware installs is not generated automatically by this repo. Prefer the package manager for packaged installs. For a private or manual install, retain the build's `install_manifest.txt` and confirm every listed path belongs to that exact build before removal. For a manual `/usr/local` install, expected paths are:

```text
/usr/local/bin/kmiller
/usr/local/share/applications/kmiller.desktop
/usr/local/share/doc/KMiller/
```

Remove them only after confirming they were installed by the target build.

The private release packet also contains `stage.tar.gz`, `SHA256SUMS`, and the frozen build's `install_manifest.txt`. These support exact staged-file review and disposable install/uninstall tests without touching live system paths.

## Portal install is opt-in

The xdg-desktop-portal integration is experimental and is not installed by default.

To include portal files in a staged/package install:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DKMILLER_INSTALL_PORTAL=ON
cmake --build build --parallel 4
DESTDIR="$PWD/stage" cmake --install build
```

This installs portal files under the configured install prefix's share directory. Do not enable portal install for a public package until the portal compatibility matrix has been manually verified.

## ABI/linkage recovery after system updates

If `kmiller` fails with a missing library such as `libpoppler.so.*` after a system update:

1. Do not overwrite the current launcher until it is backed up.
2. Rebuild from the canonical repo against current system libraries.
3. Run CTest and headless QA.
4. Replace the intended launcher only after tests pass.
5. Verify `kmiller --version` and `ldd $(command -v kmiller)`.

Minimal check:

```bash
command -v kmiller
kmiller --version
ldd "$(command -v kmiller)" | grep 'not found'
```

No output from the final command means no missing shared libraries were detected.
