#!/usr/bin/env bash
# Build and verify a PRIVATE staging packet; never install, tag or publish.
set -euo pipefail
if [[ $# != 2 ]]; then
  printf 'Usage: %s <srcdir> <version>\nCreates an isolated verified staging packet; does not install.\n' "$0" >&2
  exit 2
fi
SRCDIR="$(cd "$1" && pwd)"
VER="$2"
if [[ ! "$VER" =~ ^[0-9]+\.[0-9]+\.[0-9]+(-[A-Za-z0-9]+([.-][A-Za-z0-9]+)*)?$ ]]; then
  printf 'Invalid release version: %s\n' "$VER" >&2
  exit 2
fi
mkdir -p "$SRCDIR/releases/candidates"
PACKET="$(mktemp -d "$SRCDIR/releases/candidates/kmiller-$VER.XXXXXX")"
BUILD="$PACKET/build"
STAGE="$PACKET/stage"
exec > >(tee "$PACKET/verification.log") 2>&1
printf 'Private staging packet: %s\n' "$PACKET"
# Snapshot the actual uncommitted source too; exclude generated/private releases.
ITEMS=(CMakeLists.txt cmake src tests tools data docs)
for file in README.md INSTALL.md TROUBLESHOOTING.md PATCHNOTES.md LICENSE LICENSE.md COPYING; do
  [[ ! -f "$SRCDIR/$file" ]] || ITEMS+=("$file")
done
for item in "${ITEMS[@]}"; do
  [[ -e "$SRCDIR/$item" ]] || { printf 'Missing source input: %s\n' "$item"; exit 1; }
done
# Build from this frozen export, not a source tree another workbench can change.
tar --exclude='__pycache__' --exclude='*.pyc' --exclude='*/build' --exclude='*/build-*' -czf "$PACKET/source.tar.gz" -C "$SRCDIR" "${ITEMS[@]}"
mkdir "$PACKET/source"
tar -xzf "$PACKET/source.tar.gz" -C "$PACKET/source"
git -C "$SRCDIR" rev-parse HEAD > "$PACKET/base-commit.txt"
git -C "$SRCDIR" status --short > "$PACKET/source-worktree-status.txt"
git -C "$SRCDIR" diff HEAD --binary > "$PACKET/source.diff"
printf '%s\n' "$VER" > "$PACKET/VERSION"
cmake -S "$PACKET/source" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release \
  -DKMILLER_VERSION="$VER" -DCMAKE_INSTALL_PREFIX=/usr \
  -DKMILLER_INSTALL_PORTAL=OFF -DKMILLER_INSTALL_SOURCE_SNAPSHOT=OFF
cmake --build "$BUILD" --parallel "${KMILLER_BUILD_JOBS:-4}"
ctest --test-dir "$BUILD" --output-on-failure
mkdir "$PACKET/qa-evidence"
KMILLER_QA_EXIT_REPEATS=20 KMILLER_QA_EVIDENCE_DIR="$PACKET/qa-evidence" KMILLER_QA_SCREENSHOT_DIR="$PACKET/qa-evidence" \
  "$PACKET/source/tools/qa_headless.sh" "$BUILD/kmiller"
DESTDIR="$STAGE" cmake --install "$BUILD"
"$PACKET/source/tests/smoke/ldd_no_missing.sh" "$STAGE/usr/bin/kmiller"
ACTUAL="$(QT_QPA_PLATFORM=offscreen "$STAGE/usr/bin/kmiller" --version)"
[[ "$ACTUAL" == "KMiller $VER" ]] || { printf 'Version mismatch: %s\n' "$ACTUAL"; exit 1; }
[[ ! -e "$STAGE/usr/share/xdg-desktop-portal" ]] || { printf 'Unexpected portal installation\n'; exit 1; }
tar -czf "$PACKET/stage.tar.gz" -C "$STAGE" .
(cd "$PACKET" && sha256sum source.tar.gz stage.tar.gz stage/usr/bin/kmiller > SHA256SUMS)
printf 'AUTOMATED_GATES_PASSED\n' > "$PACKET/AUTOMATED_GATES_PASSED"
printf 'Verified private packet: %s\nNot installed, published, or approved for release. Visual and full parity gates remain separate.\n' "$PACKET"
