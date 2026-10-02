# KMiller 5.25.5 Release Notes

Status: `5.25.5-rc4` accepted and installed as Cody's local daily driver; public release approval pending.

## Release posture

KMiller 5.25.5 is a release-readiness build focused on install safety, rollback clarity, public documentation, and honest parity framing. It should be treated as a daily-driver candidate, not a complete Dolphin replacement.

## RC4 acceptance and provenance — October 2026

- Public baseline: tag `v5.25.4`, commit `46faddb125766dfff2e477f33387ee93921d3296`.
- Local committed base: branch `next/pane-cleanup-daily-driver`, commit `e4f2520c92aa57797268c4bdc2e14ec92d9abe79`.
- RC4 source overlay: reviewed 53-file manifest consisting of 20 tracked modifications and 33 first-party untracked files; generated build/release/evidence material is excluded.
- Accepted/installed RC4 binary SHA-256: `55e757b5d168356be18c5146a5a261928d21f0ad089e2cac2ceed292694af043`.
- No RC4 commit, tag, push, package publication, or public release exists yet. Private packet provenance is carried by `base-commit.txt`, `source-worktree-status.txt`, `source.diff`, `source.tar.gz`, `stage.tar.gz`, `verification.log`, and `SHA256SUMS` inside the packet.

## Changed

- Made CMake install rules prefix-aware.
  - Binary installs to `${CMAKE_INSTALL_PREFIX}/bin`.
  - Desktop entry installs to `${CMAKE_INSTALL_PREFIX}/share/applications`.
  - Documentation installs to `${CMAKE_INSTALL_PREFIX}/share/doc/KMiller`.
- Removed default hard-coded install writes to `/opt/kmiller`, `/usr/local/bin`, `/usr/local/share/applications`, `/usr/share/xdg-desktop-portal`, and `/usr/share/dbus-1/services`.
- Made portal file installation opt-in with `KMILLER_INSTALL_PORTAL=ON` because portal mode remains experimental.
- Added optional source-snapshot installation with `KMILLER_INSTALL_SOURCE_SNAPSHOT=ON`.
- Fixed release version override handling so `-DKMILLER_VERSION=5.25.5` produces a binary that reports `KMiller 5.25.5`.
- Made `src/version.h` a fallback instead of overriding the CMake-provided version string.
- Updated the About dialog to avoid overclaiming full file-manager parity and to describe the current install contract accurately.

## Added

- `README.md` with current capability summary, known limitations, dependency list, build/test/run instructions, and release gate.
- `INSTALL.md` with user-local install, rollback, prefix-aware install, portal opt-in, and ABI recovery procedures.
- `TROUBLESHOOTING.md` covering missing shared libraries, Xvfb/offscreen QA, Open With association issues, portal caveats, file-operation ambiguity, search behavior, and dialog readability.
- `docs/RELEASE_CANDIDATE_CHECKLIST.md` with backup, build, QA, manual testing, install/rollback, release notes, and approval gates.
- `.github/ISSUE_TEMPLATE/bug_report.md` with file-manager-specific reproduction, safety-impact, and diagnostics fields.

## Fixed / hardened

- `tools/qa_headless.sh` no longer fails solely because `xvfb-run` is missing. It uses Xvfb when available and falls back to `QT_QPA_PLATFORM=offscreen` otherwise.
- Archive extraction now rejects unsafe path entries instead of relying on contained extraction behavior.
- Archive replace-existing extraction now moves conflicting targets aside first and restores them if extraction fails, instead of deleting targets before extraction has succeeded.
- Archive QA now covers unsafe-path rejection, replace-existing behavior, and cleanup of replacement backup folders.
- File-operation fixture QA now covers missing-source copy failure, unwritable-destination failure, and duplicate target planning that avoids existing names.
- Headless QA disables KIO job UI delegates with `KMILLER_DISABLE_JOB_UI=1` so automated failure cases do not hang on interactive dialogs.
- Added explicit local-files-only pre-release guardrails: local paths are supported, `trash:/` and internal `filenamesearch:/` views are allowed, and unsupported remote/non-local schemes such as `sftp://` or `ftp://` are rejected with a user-facing status message.
- Added `--qa-local-file-policy` and included it in `tools/qa_headless.sh`.
- Staged install verification now demonstrates the public install layout without touching system paths.
- Miller navigation retains permanent local `/` ancestry, expandable columns, horizontal strip scrolling, subdued unified scrollbars, and middle-ellipsized long names with full-name access.
- PDF Quick Look now fits pages to the viewport, refits on resize, preserves multi-page navigation, and avoids stale content on unreadable or switched files.
- File-operation conflict dialogs are presented above their progress parent on Hyprland; the accepted Rename + Undo and Cancel scenarios preserve expected fixture state.
- Archive operations now present their busy dialog visibly above KMiller. RC4 intentionally uses an indeterminate bar rather than fabricating a percentage.
- Right-click Show Hidden Files now updates shared state so new tabs inherit the visible hidden-file setting.
- Miller views retain dangling symlinks so `[broken link]` is shown alongside `[link]` for valid links.
- Search Results retain the real-folder breadcrumb and chosen Miller view and restore the prior folder/view when cleared.

## Historical verification — June 2026 (not current-source approval)

Commands run from `/mnt/steamssd/Documents/Development/kmiller`:

```bash
cmake -B build-release-check-2 -DCMAKE_BUILD_TYPE=Release -DKMILLER_VERSION=5.25.5 -DCMAKE_INSTALL_PREFIX=/usr/local
cmake --build build-release-check-2 --parallel 4
./build-release-check-2/kmiller --version
ctest --test-dir build-release-check-2 --output-on-failure
tools/qa_headless.sh build-release-check-2/kmiller
DESTDIR="$PWD/stage-release-check-2" cmake --install build-release-check-2
ldd build-release-check-2/kmiller | grep 'not found' || true
```

Results:

- Binary reported `KMiller 5.25.5`.
- CTest passed: 1/1 tests.
- Headless QA passed using the offscreen fallback because `xvfb-run` was not installed.
- Staged install wrote only under `stage-release-check-2/usr/local/...`.
- No missing shared libraries were reported for the fresh build binary.

## Current RC4 verification

- Guided user-visible acceptance completed for Miller presentation/navigation, PDF Quick Look, archive create/extract/conflict semantics and progress presentation, dialog readability, right-click hidden-state/new-tab inheritance, Search Results, symlink labels, and native conflict/progress/undo behavior.
- CTest passes 11/11; complete contained QA and the native stacking diagnostic pass.
- A private prefix-staged RC4 packet passes checksums, exact eight-file stage inventory, portal exclusion, linkage/version checks, isolated startup, exact staged uninstall with no file residue, and a disposable RC3 → RC4 → exact RC3 rollback cycle.
- The installed local launcher is RC4; public release remains a separate decision.

## Known limitations still requiring honest release framing

- Daily-driver observation may still expose real-world regressions outside the synthetic acceptance matrix.
- Video/audio preview implementation exists; codec and target-desktop playback acceptance have not been verified in the September hardening pass.
- Archive progress is indeterminate. Truthful determinate percentage/current-item reporting is deferred for long jobs; RC4 does not simulate progress.
- Long/cross-filesystem cancellation and partial-failure behavior needs broader real-world validation.
- Trash undo is wired through KIO but should be verified in the target desktop session.
- Remote filesystem support remains out of scope for this pre-release; unsupported remote/non-local schemes are intentionally blocked rather than silently treated as supported.
- Portal/file-chooser integration is experimental and opt-in.
- Advanced Dolphin features such as split panes, content indexing, tags, batch rename, terminal panels, plugins, and full network-location management remain out of scope.
- Breadcrumb/path-bar reroot semantics remain a separate design question and are not implied by Miller-navigation acceptance.
- The current binary is linked to Poppler Qt6. A future Qt PDF migration is authorized as a separate lane; no ABI-compatibility symlink or Poppler pin is part of RC4.
