# KMiller 5.25.5 Release Notes

**Released:** 2026-11-27
**Tag:** `v5.25.5` (from `v5.25.4`)

KMiller 5.25.5 is a major stability, safety, and daily-driver upgrade focused on Finder-style Miller columns, asynchronous Quick Look previews, KIO-backed phones & network drives, and hardened file/archive operations.

## Highlights

### Miller Columns
- Single shared `QFileSystemModel` across all Miller columns for smoother navigation and lower memory use.
- Hybrid flexible-fill columns with draggable per-column resize handles, double-click auto-fit, folder disclosure chevrons, `Ctrl+A` select-all, and live status-bar sync.
- Safe KIO-routed drag-and-drop (`Move` / `Ctrl+Drop` copy) with self/descendant rejection, conflict handling, progress, and Undo support.
- Subtle inactive-column selection tint (`#505050` in Dark mode, `#dcdcdc` in Light/Finder) and styled dark scrollbars/zoom slider.

### Quick Look & Preview Pane
- Asynchronous off-thread PDF rendering (`BoundedPdfRenderer`) across Quick Look, side preview pane, and thumbnails, with viewport fitting, resize refitting, Previous/Next page controls, opaque paper, and safe locked/unreadable fallback.
- Syntax highlighting (`QuickLookHighlighter`) for source code, config files, and Markdown.
- Read-only archive content previews (`.zip`, `.tar.*`, `.7z`) directly in Quick Look.
- Theme-aware Quick Look (`Light`, `Finder`, `Dark`, `Default`) and text snippets in the side preview pane.
- Verified image, PDF, archive, and video/audio playback previews (including J/K/L playback controls and Up/Down file stepping).

### Phones, Network Drives & Daily-Driver Extras
- Unlocked KDE KIO device & network protocols (`mtp:/`, `afc:/`, `kdeconnect://`, `sftp://`, `smb://`, `fish://`, `nfs://`, `ftp://`, `ftps://`, `davs://`, `webdavs://`, `remote:/`) for browsing and KIO file operations (copy, move, paste, drag-and-drop, open, rename, new folder, permanent delete, and remote `Go Up`).
- Automatic switch from Miller Columns to Details view when opening a remote/device location, and automatic restore back to Miller Columns when returning to a local folder.
- Added **Go → Network**, **Go → Connect to Server…** (`Ctrl+K`), and URL support in **Go to Folder…** (`Ctrl+Shift+G`).
- Added **Tab Session Restore** (with Preferences toggle) and Finder-style **Batch Rename** (`BatchRenamePlanner` + `BatchRenameDialog`).
- Updated symlink styling to clean *italics* for valid links (matching Dolphin) while preserving clear *italicized* `[broken link]` labels and warning tint, plus symlink target inspection in Properties.
- Added original SVG/PNG app icons (`data/kmiller.svg`, `data/kmiller.png`), AppStream metadata, GitHub Actions CI, and a reference Arch `PKGBUILD`.

### Safety, Packaging & Verification
- Hardened archive extraction with unsafe-path/symlink/resource-limit rejection, cancellation, and rollback on replace-existing failure; atomic single-component New File creation (`SafeFileCreator`).
- Native conflict-over-progress stacking accepted on Hyprland (Rename + Undo and Cancel).
- Wrapper-only `libpoppler-qt6` linkage (`PkgConfig::PopplerQt6`) to prevent breakages on rolling Poppler core SONAME updates.
- Prefix-aware CMake installs with opt-in experimental portal installation and compile-time QA separation (`KMILLER_ENABLE_QA=OFF` for release builds).
- Verified with 15/15 Release CTests, 18/18 QA CTests, and Bubblewrap-contained headless QA (15 functional groups + 10/10 normal exits + launch smoke).

## Known Limitations
- Archive operations use an indeterminate busy dialog; determinate percentage/current-item reporting is deferred.
- Remote/device locations use Details/Icons/Compact views (not Miller Columns) and rely on installed KDE KIO workers (`kio-extras`, `kio-fuse`). Quick Look inline previews, archive create/extract, Batch Rename, Open Terminal, Create Symlink, and Properties remain local-only.
- Portal/file-chooser integration is experimental and opt-in (`-DKMILLER_INSTALL_PORTAL=ON`).
- Split panes, content indexing, tags, integrated terminal panels, and plugins are out of scope for 5.25.5.
