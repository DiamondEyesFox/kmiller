#!/usr/bin/env bash
set -euo pipefail
repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
build=$(mktemp -d "${TMPDIR:-/tmp}/kmiller-archive-safety-build-XXXXXX")
trap 'rm -rf -- "$build"' EXIT
/usr/lib/qt6/moc "$repo/src/ArchiveService.h" -o "$build/moc_ArchiveService.cpp"
# Qt6 headers/libraries are explicit: PATH moc may refer to Qt5.
${CXX:-c++} -std=c++17 -fPIC -Wall -Wextra \
    $(pkg-config --cflags Qt6Core Qt6Concurrent) -I/usr/include/KF6/KArchive \
    "$repo/tests/archive_safety/regression.cpp" "$build/moc_ArchiveService.cpp" \
    -o "$build/regression" $(pkg-config --libs Qt6Core Qt6Concurrent) -lKF6Archive
QT_LOGGING_RULES='*.info=true' "$build/regression"