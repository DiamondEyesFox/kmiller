# KMiller

KMiller is a Qt/KDE Frameworks file manager for Linux focused on Miller-column navigation, Quick Look style previews, and everyday local-file workflows.

Current status: **5.25.5-rc4 is the accepted local daily driver; public release approval remains pending**. KMiller brings Finder-like Miller columns and Quick Look to Linux. Those are its defining workflows; alternative views are secondary. Mature file-operation safety and predictable navigation are release requirements, not a claim to clone every Dolphin feature.

## What works today

- Miller-column folder navigation backed by a single shared filesystem model, with draggable per-column resize dividers, double-click auto-fit, folder chevrons, `Ctrl+A` select-all, and KIO-routed drag-and-drop (Move / Ctrl+Copy with Undo, conflict handling, and progress).
- Alternative icon, details, compact, and search-results views.
- Asynchronous, theme-aware Quick Look previews for images, multi-page PDFs (fitted page rendering, Previous/Next controls, resize refitting, opaque paper, unreadable/locked fallback), syntax-highlighted code/Markdown, read-only archive contents, and folders; side preview pane with async images/PDFs and text snippets.
- Everyday local-file operations through KDE KIO: copy, move/cut-paste, duplicate, inline rename, Finder-style Batch Rename (with live preview and collision/name validation), trash, permanent delete, new folder, and atomic single-component new file.
- Archive create/extract support for common formats through KDE KArchive, with QA coverage for basic extraction, unsafe-path/symlink/resource-limit rejection, cancellation, and non-destructive conflict handling.
- Open With support with KDE service metadata and GIO/XDG fallback discovery for local files.
- Symlink styling uses *italicized* names for valid links (matching Dolphin) while preserving clear `[broken link]` labels and warning tint for dangling links, plus symlink target inspection in Properties.
- Native conflict/progress stacking accepted on Hyprland, including Rename + Undo and Cancel scenarios on disposable fixtures.
- Shared hidden-file settings across right-click View actions and newly opened tabs, plus optional tab session restore on startup.
- Phones, cameras, and network drives via KDE KIO (`mtp:/`, `afc:/`, `kdeconnect:/`, `sftp://`, `smb://`, `nfs://`, `ftp://`, `webdavs://`, `remote:/`): browse via the Places sidebar, `Go → Network`, `Go → Connect to Server…` (`Ctrl+K`), or `Go to Folder…` (`Ctrl+Shift+G`), with automatic switch from Miller to Details view (and automatic restore back to Miller on local folders) plus KIO copy, move, paste, drag-and-drop, open, rename, new folder, and permanent delete. Unsupported web/non-filesystem schemes (`http://`, `https://`, etc.) remain blocked.
- Headless QA fixture covering file operations, local/remote KIO location policy, archive safety, Open With discovery, search behavior, settings application, dialog text, context-menu policy, symlink display styling, Miller columns, Quick Look/preview, UI polish, batch rename, and startup smoke.

## Known limitations

Treat these as explicit release limitations:

- Video/audio preview code exists, but codec, playback and target-desktop acceptance remain unverified in this hardening pass.
- Archive operations present a visible indeterminate busy dialog. Truthful determinate percentage/current-item reporting is deferred for long jobs; progress is not simulated.
- Long/cross-filesystem cancellation and partial-failure behavior still needs broader real-world validation beyond the accepted conflict/cancel fixtures.
- Trash undo is wired through KIO, but should still be manually verified in the target desktop session before a public release.
- Remote/device locations (`mtp:/`, `sftp://`, `smb://`, etc.) rely on installed KDE KIO workers (such as `kio-extras` and `kio-fuse`) and use Details/Icons/Compact views rather than Miller Columns. Local-only features (Quick Look inline previews, archive compress/extract, Batch Rename, Open Terminal, Create Symlink, and Properties) remain restricted to local files.
- Portal/file-chooser integration exists but is experimental and is not installed by default.
- Archive extraction uses in-process rollback and retains originals when recovery fails; it is not crash-durable or isolated from concurrent directory edits. RAR and archive/destination symlinks are refused. Compression requires a new output name. Linux `/proc` and `renameat2` are required; unsupported filesystems fail closed. Full directory metadata/xattr preservation is not guaranteed.
- Advanced Dolphin features such as split panes, content indexing, tags, integrated terminal panels, plugins, and network-location management are out of scope for this release candidate.

## Dependencies

Package names vary by distribution. On Arch-style systems the required stack is:

- CMake and a C++17 compiler
- Qt 6 Widgets, Multimedia, DBus, Concurrent
- KDE Frameworks 6: KIO and KArchive
- Poppler Qt6 and `pkg-config` (`poppler-qt6` and `pkgconf` on Arch)
- extra-cmake-modules / ECM
- dbus for QA sessions
- Optional for GUI smoke tests: Xvfb (`xvfb-run`). If Xvfb is unavailable, `tools/qa_headless.sh` falls back to Qt's `offscreen` platform.
- RAR fallback is disabled until safe containment can be guaranteed; installing an external helper does not enable it.

## Build

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
./build/kmiller --version
```

To force a release-candidate version string:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DKMILLER_VERSION=5.25.5-rc4
cmake --build build --parallel 4
```

## Test

```bash
ctest --test-dir build --output-on-failure
tools/qa_headless.sh build/kmiller
```

The headless QA script uses a disposable fixture tree and isolated XDG config/cache/runtime directories.

## Run without installing

```bash
./build/kmiller --path "$HOME"
```

## Install, uninstall, and rollback

See [`INSTALL.md`](INSTALL.md).

## Troubleshooting

See [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md).

## Release gate

A release candidate should include:

1. Clean or explained git status.
2. Backup/rollback path.
3. Successful build.
4. Passing CTest linkage smoke.
5. Passing `tools/qa_headless.sh build/kmiller`.
6. Manual guided QA on disposable files.
7. Installed launcher version/linkage verification if refreshing a local launcher.
8. Accurate release notes and known limitations.

The RC4 change set has completed guided visual/manual acceptance for Miller presentation, PDF Quick Look, archive behavior/presentation, dialog readability, settings/tab inheritance, Search Results, symlink labels, and conflict/progress/undo scenarios. Publication still requires reproducible release packaging, documentation/provenance review, clean-history decisions, and explicit release authorization.
