# KMiller 5.25.5-rc2 — source and release assessment

> **Historical evidence only.** This dated RC2 assessment is superseded by the accepted RC4 evidence and is not current release authority. See [`RELEASE_NOTES_5.25.5.md`](RELEASE_NOTES_5.25.5.md) and [`RELEASE_CANDIDATE_CHECKLIST.md`](RELEASE_CANDIDATE_CHECKLIST.md) for the current candidate state.

Date: 2026-09-04. Product: Finder-like Miller-column browsing and Quick Look on Linux. This is not a commitment to reproduce every Dolphin feature.

## Verdict

**Private trial candidate with verified application-local shutdown mitigation; public/native acceptance still pending.** The first frozen packet (`kmiller-5.25.5-rc2.Lv6fzm`) failed its exit gate and remains invalid. Debugging traced both directory-list and Places disk-free-space job destruction into KIO threaded-worker waits. KMiller now defaults to KIO's supported separate-process workers before Qt initialization, honoring explicit overrides. The integrated application passes the full QA suite plus 20 consecutive normal exits with the shell override unset. A new frozen packet must independently reproduce all gates; only a packet containing `AUTOMATED_GATES_PASSED` is verified. Not approved for public release or full Finder/Dolphin parity. A suffix is not release approval. Native desktop acceptance, especially Miller presentation and real file-operation dialog/cancel/undo behavior, remains a gate. The installed launcher and live settings were not changed during this pass. No commit, tag, push or publication was performed.

## Unpublished provenance

The inspected origin/main is public 5.25.4 at `46faddb`; local branch `next/pane-cleanup-daily-driver` is eight commits ahead at `e4f2520c92aa57797268c4bdc2e14ec92d9abe79`. Those commits extract file-operation coordination, deletion text, context-menu policies, search policy and settings application, fix dialog readability, and strengthen policy QA. They are useful separation-of-responsibility work, not proof of consumer-grade release readiness.

A further uncommitted/untracked layer contained local-only guards, archive hardening, pane saved-state repair, build/install changes and release documentation. This pass preserves that work rather than resetting to GitHub. Initial source backup: `releases/kmiller-backups/rc-audit-20260904-182132/source-before.tar.gz`. Each new release packet captures tracked AND selected untracked source, HEAD, worktree status, binary diff, build/test log and checksums. Generated build directories are excluded. Source mutation and installed-app state are separate.

## Changes in this pass

- **Version/build:** separate numeric CMake project version from full application prerelease identity; reject invalid release identifiers; regression-test normal, prefixed and prerelease/dirty versions. Frozen release exports build with an explicit version and install only into a private DESTDIR. Portal installation remains opt-in.
- **Archive safety:** Keep Existing actually preserves conflicting files; extraction uses no-follow pinned directory paths; replacements use unique recovery backups and report recovery mappings if rollback fails; compression builds a temporary archive and publishes without clobbering an existing output. UI now asks for an unused archive filename instead of offering an unsupported overwrite.
- **Duplicate cancellation:** stop the queue on KJob cancellation; report attempted rather than planned operations; remove the self-owning continuation cycle; bound callbacks to the context lifetime. An injectable asynchronous job factory makes cancellation/error/lifetime cases deterministic without touching user data.
- **Miller workflow:** active-column selection remains usable when focus moves to search, path input, menus or preview; modified selection does not accidentally navigate; keyboard folder navigation updates path/history; leaving recursive search restores the prior view; preferences propagate to existing/new panes; tab shortcuts work across input focus contexts. Tests exercise the real MainWindow/Pane/MillerView implementation.
- **Quick Look:** multi-page PDF preview with Previous/Next controls, PageUp/PageDown, page counts, bounds and reset-on-file-switch. PDF raster edges are capped at 2048 pixels. Corrupt, empty and locked PDFs have an explicit fallback rather than retaining stale pages. Text/image/folder/unsupported switching and Space/Escape close receive widget coverage. Media preview code already existed; media playback was not exercised in this pass.
- **QA reliability:** bounded subprocess execution, disposable configuration/data/fixture roots, KIO listing teardown handling, and repair of a double-owned menu in the newly added test harness. The later intermittent exit failure required a KIO process-worker default, not just lister waiting. See `TROUBLESHOOTING.md` for the supported mechanism, runtime versions and explicit-override caveat. Successful per-group logs are retained when an evidence directory is requested.

## Verified before packaging

The integrated Release build reports `KMiller 5.25.5-rc2`. CTest passes 11/11 entries: archive safety, five version identity cases, three worker-policy default/override cases, linkage, and duplicate coordination. Archive safety contains 15 test cases. Duplicate QtTest reports 13 passes including initialization/cleanup; these are asynchronous controlled KJobs, not an end-to-end native KIO dialog test.

`tools/qa_headless.sh build-rc2-20260904/kmiller` passes 15 functional groups, repeated normal UI exits (20 required by packaging), plus startup smoke, including actual fixture operations, archive paths, policy checks, Miller workflows and Quick Look widgets. The startup smoke is a bounded launch, not a soak test. `git diff --check` passes. The final package must independently reproduce these gates from its frozen source and contain `AUTOMATED_GATES_PASSED`; absence of that marker means packaging did not complete successfully.

An offscreen fixture screenshot shows readable two-column Miller layout with its selector and search row. It is NOT Cody's live desktop or visual acceptance. Its ancestor-selection indication is not visually explicit; status counting scope and real theme/icon rendering deserve native review. Do not equate this controlled screenshot with the untouched saved-state/compositor scenario.

## Deliberate limitations and acceptance gaps

1. **Native Miller acceptance:** preserve and test the actual copied saved state, selector/search visibility, column resize/scroll, ancestor context, selection counts, theme readability and preview behavior. Historical visual acceptance is not retroactively supplied by these tests.
2. **File-operation trust:** live GUI conflict decisions, long/cross-filesystem operation cancellation and partial results, permission failures and undo need a recorded desktop acceptance matrix. Existing KIO integration is not the same as a complete verified transaction journal.
3. **Archive boundaries:** RAR and archives containing symlinks are refused. Compression refuses an existing output. No crash/power-loss durability, complete metadata preservation, or adversarial concurrent-rename guarantee is claimed. These restrictions are safer than silently exposing unsupported recovery behavior.
4. **Quick Look:** audio/video playback, codecs, sibling navigation on native desktop, very large/malformed document responsiveness and broad document plug-ins are not established by the current PDF/text/image tests.
5. **Remote files:** mutating workflows remain local-file-only guarded. This is an explicit product limit, not remote/KIO protocol parity. Network browsing capability must not imply remote write support.
6. **Release portability:** the staged binary is built for the current host libraries, not a portable AppImage or multi-distribution-certified package. Open With mixed-desktop behavior, clean-machine installation and public publication approval remain separate.
7. **Feature breadth:** Finder tags, smart folders and broad metadata integration are not claimed. Prior informal parity percentages are not release evidence.

## Reproduce

```bash
cmake -S . -B build-rc2 -DCMAKE_BUILD_TYPE=Release -DKMILLER_VERSION=5.25.5-rc2
cmake --build build-rc2 --parallel 4
ctest --test-dir build-rc2 --output-on-failure
tools/qa_headless.sh build-rc2/kmiller
tools/build_release.sh "$PWD" 5.25.5-rc2
```

The last command creates a unique private packet in `releases/candidates/`, builds from its source export, reruns the gates, stages installation, verifies version/linkage/portal exclusion, and writes checksums. It does not replace the local launcher or publish anything.
