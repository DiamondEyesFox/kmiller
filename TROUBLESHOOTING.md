# KMiller Troubleshooting

## `kmiller: error while loading shared libraries: libpoppler.so.*: cannot open shared object file`

Cause: rolling distributions can update Poppler, Qt, or KDE Frameworks ABI versions. A copied launcher binary may still point at the old shared object.

Fix:

```bash
cd /mnt/steamssd/Documents/Development/kmiller
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
tools/qa_headless.sh build/kmiller
ldd build/kmiller | grep 'not found'
```

If no missing libraries are reported, refresh the intended launcher using the backup-first flow in `INSTALL.md`.

## Exit hangs after successful UI checks

On KIO 6.28.0 / Qt 6.11.1, immediate widget teardown reproduced a wait between the GUI thread and threaded local KIO workers. Both directory-list and Places disk-free-space job destruction appeared in debugger traces. Waiting only for directory listings is insufficient.

KMiller defaults `KIO_ENABLE_WORKER_THREADS` to `0` before Qt initialization, using KIO's supported separate-process local workers. This preserves UI features and is an application-local robustness mitigation, not an upstream library repair. Explicit environment values are honored; setting `KIO_ENABLE_WORKER_THREADS=1` opts back into the reproduced threaded path. Separate processes incur startup/process overhead.

Check the effective policy with `build/kmiller --qa-worker-policy`. The QA runner repeats normal UI exit ten times by default; release packaging requires twenty. `KMILLER_QA_KEEP=1` preserves disposable fixtures and logs after a failure. No `_exit`, ignored timeout, disabled sidebar, or test-success override is used.

Upstream implementation reference: <https://github.com/KDE/kio/blob/v6.28.0/src/core/worker.cpp> (`createWorker` and `deref`).

## Headless QA says `xvfb-run: No such file or directory`

The QA runner now falls back to Qt's `offscreen` platform when `xvfb-run` is unavailable. If a GUI smoke issue only reproduces under X11, install Xvfb and rerun:

```bash
tools/qa_headless.sh build/kmiller
```

## Open With list is empty or missing expected apps

KMiller uses desktop MIME associations and KDE service metadata where available. Mixed desktop sessions such as Hyprland can have stale KDE service cache while GIO/Thunar still sees handlers.

Try:

```bash
gio mime text/plain
kbuildsycoca6 --noincremental
```

Then relaunch KMiller and retry Open With. Custom command fallback should remain available even if association discovery is incomplete.

## Portal mode does not appear or opens the wrong file chooser

Portal support is experimental and is not installed by default. Confirm whether the build/install was configured with:

```bash
-DKMILLER_INSTALL_PORTAL=ON
```

Also check the active portal configuration for the desktop session. Do not rely on portal mode for a release claim until the compatibility matrix has been manually tested.

## Remote or non-local locations are rejected

KMiller 5.25.5 is framed as a local-file pre-release. Local `file://` paths are supported, `trash:/` and internal `filenamesearch:/` views are allowed, and remote/network schemes such as `sftp://` or `ftp://` are intentionally not release claims yet.

If you need remote filesystem workflows, use Dolphin, Thunar, or another KIO/GVfs-aware file manager until KMiller has an explicit remote-path compatibility matrix.

Run the noninteractive policy check with:

```bash
dbus-run-session -- env QT_QPA_PLATFORM=offscreen build/kmiller --qa-local-file-policy /tmp
```

## File operation outcome is unclear

Use disposable fixtures first. For release-candidate testing, run:

```bash
tools/qa_headless.sh build/kmiller
tools/run_manual_qa_harness.sh "$HOME/Downloads/Kmiller Testing Folder"
```

If a copy, move, delete, trash, archive, or Open With workflow feels ambiguous, record:

- source path
- destination path
- view mode
- operation attempted
- status-bar message or dialog text
- whether the filesystem result matched the message

Do not test risky operations against irreplaceable files.

## Search shows odd paths or does not restore the previous folder

Search should use the internal Search Results surface, keep focus in the search field while typing, hide raw `filenamesearch:/` URLs from the path display, and restore the previous folder/view when cleared.

Run:

```bash
dbus-run-session -- env QT_QPA_PLATFORM=offscreen build/kmiller --qa-search-ui /tmp
```

If this passes but the GUI regresses in a real session, capture the exact starting folder, view mode, search text, and clear-search action.

## Dark or unreadable dialog text

Run:

```bash
dbus-run-session -- env QT_QPA_PLATFORM=offscreen build/kmiller --qa-dialog-text
```

If manual dialogs still render poorly, record the theme, color scheme, compositor/session, and the exact dialog title.
