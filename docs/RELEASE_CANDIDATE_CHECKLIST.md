# KMiller Release Candidate Checklist

Use this checklist before tagging or publishing a KMiller release candidate.

## 0. Scope and rollback

- [ ] Intended release version chosen.
- [ ] Release posture chosen: local trial, private GitHub release, public pre-release, or public release.
- [ ] Backup created before source/install changes.
- [ ] Rollback path recorded for any installed launcher.
- [ ] Git status is clean or every dirty/untracked file is explained.

## 1. Build and linkage

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DKMILLER_VERSION=<version>
cmake --build build --parallel 4
./build/kmiller --version
ctest --test-dir build --output-on-failure
ldd build/kmiller | grep 'not found'
```

Expected:

- version matches the intended release label
- CTest passes
- no missing shared libraries

## 2. Automated QA

```bash
tools/qa_headless.sh build/kmiller
```

Expected coverage:

- fixture file operations
- search UI state
- archive create/extract/traversal checks
- archive naming/conflict policy
- file operation naming/conflict policy
- Open With discovery
- settings application
- symlink labels
- dialog readability policy
- context-menu policy
- startup smoke at fixture path

## 3. Manual QA

```bash
tools/run_manual_qa_harness.sh "$HOME/Downloads/Kmiller Testing Folder"
```

Required manual coverage:

- Miller, icon, details, compact, and search-results view sanity
- copy, move, duplicate, rename, trash, permanent delete, new file/folder
- conflict handling and permission-denied behavior with disposable files
- search and clear-search restoration
- Open With for text, image, PDF, unknown extension, and custom command
- Quick Look for image, text, and PDF
- symlink and broken-symlink labels
- archive create/extract and conflict prompts
- installed launcher version/linkage if refreshing local launcher

## 4. Install/rollback check

For Cody-local trial builds, follow `INSTALL.md` user-local launcher flow:

- [ ] previous `~/.local/bin/kmiller` backed up
- [ ] new launcher installed intentionally
- [ ] `~/.local/bin/kmiller --version` matches expected release
- [ ] `ldd ~/.local/bin/kmiller | grep 'not found'` reports nothing
- [ ] rollback from backup is possible

For packaged/staged builds:

- [ ] `DESTDIR` staging layout reviewed
- [ ] portal files absent unless `KMILLER_INSTALL_PORTAL=ON` was intentional
- [ ] uninstall/removal list is documented

## 5. Honest release notes

Release notes must state:

- what is supported
- what changed since 5.25.4
- known limitations
- portal status
- archive caveats
- file-operation trust caveats
- recovery path for missing shared libraries
- exact commit/tag/artifact provenance

## 6. Decision

Do not publish until Cody explicitly approves one of:

- keep as local trial build
- tag only
- private/pre-release publication
- public release
- defer/reject release candidate

## RC4 evidence checkpoint — 2026-10-01

- [x] Version selected: `5.25.5-rc4`.
- [x] Post-`v5.25.4` source inventory and guided acceptance completed.
- [x] Rollback source and installed RC3 binary preserved.
- [x] Canonical rebuild matches accepted RC4 SHA-256 `55e757b5d168356be18c5146a5a261928d21f0ad089e2cac2ceed292694af043`.
- [x] CTest 11/11, contained QA, native stacking diagnostic, version, linkage, and diff hygiene passed.
- [x] Private prefix-staged packet passed checksum, exact stage inventory, portal exclusion, isolated startup, uninstall-with-no-residue, and disposable RC3→RC4→RC3 rollback checks.
- [ ] Final clean-history/commit plan approved and executed.
- [ ] Final artifact rebuilt from the approved committed/tagged source.
- [ ] Public release posture explicitly approved.
