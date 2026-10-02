---
name: Bug report
about: Report a KMiller bug or unsafe/ambiguous file-manager behavior
title: "[Bug]: "
labels: bug
assignees: ""
---

## Summary

What happened?

## Expected behavior

What should KMiller have done?

## Actual behavior

What did KMiller do instead?

## Operation type

Check all that apply:

- [ ] Launch/startup
- [ ] Navigation
- [ ] Copy
- [ ] Move/cut-paste
- [ ] Duplicate
- [ ] Rename
- [ ] Trash
- [ ] Permanent delete
- [ ] Undo/redo
- [ ] Archive create
- [ ] Archive extract
- [ ] Search
- [ ] Open With
- [ ] Quick Look / preview
- [ ] Settings
- [ ] Portal/file chooser
- [ ] Install/build/package
- [ ] Other

## Paths involved

Use disposable examples when possible. Do not paste private paths if they reveal sensitive information.

- Source path(s):
- Destination path:
- View mode: Miller / Icons / Details / Compact / Search Results
- Filesystem type if known: local ext4/btrfs, removable drive, network mount, etc.

## Safety impact

- [ ] Cosmetic/UI only
- [ ] Confusing/ambiguous result
- [ ] Operation failed but data remained safe
- [ ] Potential data loss
- [ ] Confirmed data loss
- [ ] Crash/hang

## Reproduction steps

1.
2.
3.

## Diagnostics

Please paste the output of:

```bash
kmiller --version
ldd "$(command -v kmiller)" | grep 'not found' || true
```

If you built from source:

```bash
git rev-parse --short HEAD
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
tools/qa_headless.sh build/kmiller
```

## Desktop/session

- Distribution:
- Desktop/session: KDE Plasma / GNOME / Hyprland / XFCE / other
- Qt/KDE Frameworks versions if known:
- Poppler version if relevant:

## Screenshots or logs

Attach screenshots, terminal output, or the manual QA report if available.
