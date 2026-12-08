<div align="center">
  <img src="data/kmiller.svg" alt="KMiller icon" width="88" />
  <h1>KMiller</h1>
  <p><strong>A Finder-style Miller-columns &amp; Quick Look file manager for Linux</strong></p>
  <p>
    <a href="https://github.com/DiamondEyesFox/kmiller/releases/tag/v5.25.5"><img src="https://img.shields.io/badge/release-v5.25.5-2d7ff9?style=flat-square" alt="Release v5.25.5" /></a>
    <a href="https://github.com/DiamondEyesFox/kmiller/actions/workflows/ci.yml"><img src="https://github.com/DiamondEyesFox/kmiller/actions/workflows/ci.yml/badge.svg" alt="CI" /></a>
    <img src="https://img.shields.io/badge/Qt-6-41CD52?style=flat-square&logo=qt&logoColor=white" alt="Qt 6" />
    <img src="https://img.shields.io/badge/KDE_Frameworks-6-1D99F3?style=flat-square&logo=kde&logoColor=white" alt="KDE Frameworks 6" />
  </p>
</div>

<p align="center">
  <img src="docs/screenshots/quicklook.png" alt="KMiller Quick Look over Miller Columns" width="100%" />
</p>

<p align="center">
  <img src="docs/screenshots/miller-columns.png" alt="KMiller Miller Columns and Side Preview Pane" width="100%" />
</p>

KMiller brings macOS Finder's **Miller columns** and **Quick Look** workflow to Linux, built natively with Qt 6 and KDE Frameworks 6 (KIO).

## Features

- **Miller Columns** — Fast, single-model column navigation with hybrid flexible-fill sizing, draggable column dividers, double-click auto-fit, folder disclosure chevrons, italicized symlink styling, `Ctrl+A` select-all, and drag-and-drop (Move / `Ctrl+Drop` Copy) backed by KDE KIO with Undo and conflict handling.
- **Quick Look (`Space`) & Side Preview Pane** — Instant, non-blocking previews for:
  - Images (PNG, JPEG, WebP, SVG, GIF, and more)
  - Multi-page PDFs (viewport-fitted rendering, Previous/Next page controls, live resize refitting)
  - Video & audio playback with `J` / `K` / `L` transport controls
  - Syntax-highlighted source code, configs, and Markdown
  - Read-only archive contents (`.zip`, `.tar.*`, `.7z`)
  - Up/Down arrow stepping while Quick Look stays open
- **Everyday File Management** — Copy, move, duplicate, inline rename, Finder-style **Batch Rename** with live preview, Trash, permanent delete, built-in archive compress/extract (`.zip`, `.7z`, `.tar.*`), recursive folder search, and Open With support.
- **Phones & Network Drives** — Browse and transfer files with Android (`mtp:/`), iPhone (`afc:/`), KDE Connect (`kdeconnect://`), SSH/SFTP (`sftp://`, `fish://`), Samba (`smb://`), NFS, FTP, and WebDAV via the Places sidebar, **Go → Network**, or **Connect to Server… (`Ctrl+K`)**. Automatically switches from Miller Columns to Details view on remote locations and restores Miller Columns when returning to local folders.
- **Tabs & Themes** — Multi-tab browsing with optional **Tab Session Restore**, synchronized hidden-file toggles across tabs, plus **Dark**, **Light**, **Finder**, and **System** themes. Alternative **Icons**, **Details**, and **Compact** views are also included.

## Keyboard Shortcuts

| Shortcut | Action |
| --- | --- |
| `Space` | Toggle Quick Look preview |
| `Left` / `Right` | Navigate between Miller columns |
| `Up` / `Down` | Move selection (also steps files while Quick Look is open) |
| `J` / `K` / `L` | Rewind / Play-Pause / Fast-forward in Quick Look video/audio |
| `F2` | Rename (opens Batch Rename when multiple items are selected) |
| `Ctrl+Shift+G` | Go to Folder (accepts local paths or remote URLs) |
| `Ctrl+K` | Connect to Server (SFTP, SMB, MTP, etc.) |
| `Ctrl+T` / `Ctrl+W` | New tab / Close tab |
| `Ctrl+Shift+N` | New folder |
| `Ctrl+Z` | Undo last file operation |

## Download

Grab the single-file **AppImage** from the [Releases page](https://github.com/DiamondEyesFox/kmiller/releases/latest) — no compiling or dependency installation needed (works on Ubuntu 24.04+, Linux Mint 22+, Fedora, Arch, SteamOS, and most modern x86_64 Linux desktops):

```bash
chmod +x KMiller-5.25.5-x86_64.AppImage
./KMiller-5.25.5-x86_64.AppImage
```

*(You can also double-click it after marking it executable in your file manager, or integrate it with [Gear Lever](https://flathub.org/apps/it.mijorus.gearlever) / AppImageLauncher.)*

## Nix

### Run and build

```bash
nix run .#         # build and launch the app
nix build .#       # build only; binary ends up at result/bin/kmiller
nix develop        # shell with all build dependencies for manual cmake builds
nix flake check    # build with the repo's ctest smoke suite and run it
```

### NixOS / Home Manager

```nix
# flake.nix — add the input
inputs.kmiller.url = "github:DiamondEyesFox/kmiller";

# configuration.nix — system-wide
{ inputs, pkgs, ... }:
{
  environment.systemPackages = [ inputs.kmiller.packages.${pkgs.system}.default ];
}

# home.nix — user packages
{ inputs, pkgs, ... }:
{
  home.packages = [ inputs.kmiller.packages.${pkgs.system}.default ];
}
```

## Building from Source (Optional)

If you prefer a native system build:

### Dependencies (Arch Linux)

```bash
sudo pacman -S cmake extra-cmake-modules pkgconf qt6-base qt6-multimedia qt6-svg kio karchive kwidgetsaddons poppler-qt6
```

*(Optional for phones & network drives: `kio-extras`, `kio-fuse`, `libmtp`.)*

### Build & Run

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/kmiller
```

To install to `~/.local` (or `/usr`), see [`INSTALL.md`](INSTALL.md) or the reference [`packaging/arch/PKGBUILD`](packaging/arch/PKGBUILD). To run the automated test suite:

```bash
ctest --test-dir build --output-on-failure
```

## Known Limitations

- **Remote & phone locations** use Details/Icons/Compact views rather than Miller Columns, and local-only tools (Quick Look, archives, Batch Rename, Open Terminal, Create Symlink, Properties) currently apply to local files only.
- **Archive progress** currently shows an indeterminate busy indicator rather than a per-file percentage.
- **RAR archives** are not supported (common formats `.zip`, `.7z`, and `.tar.*` are built in).
- **Desktop file-chooser portal** integration is experimental and disabled by default (`-DKMILLER_INSTALL_PORTAL=ON`).

## Documentation

- [`INSTALL.md`](INSTALL.md) — User-local and system installation, uninstall, and rollback
- [`PATCHNOTES.md`](PATCHNOTES.md) — Version history and changelog
- [`docs/RELEASE_NOTES_5.25.5.md`](docs/RELEASE_NOTES_5.25.5.md) — Detailed 5.25.5 release notes
- [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md) — Common issues and fixes

