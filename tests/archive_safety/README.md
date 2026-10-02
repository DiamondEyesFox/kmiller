# Archive safety regression gate

Run from the repository root:

```sh
bash tests/archive_safety/run.sh
```

The runner builds `regression.cpp`, which includes the **actual**
`src/ArchiveService.cpp`, plus Qt6-generated ArchiveService moc output. It uses
Qt6 Core/Concurrent and KF6Archive; no application installation or CMake changes.
The build and fixture directories are freshly allocated temporary directories;
cleanup removes only those owned directories. Expected summary:

```text
archive_safety: 15 tests passed
```

Coverage: existing files and nested merges; both directions of file/directory
conflicts; destination root/ancestor/child/dangling symlinks; archive symlinks;
legacy PID backup sentinel preservation; destination hard-link preservation;
replacement rollback after a late extraction error; injected failed recovery
surviving QTemporaryDir destruction and reporting its recovery directory;
no-clobber restore; invalid/empty creation inputs and existing output preservation;
output symlinks and output-inside-source prevention; no-replace publication race
primitive; ZIP, TAR, gzip, bzip2, xz and 7z round trips; disabled RAR capability.

## Behavioral changes and limits

- Existing archive outputs are always refused. Creation writes a same-directory
  temporary file and publishes only after archive close via Linux
  `renameat2(RENAME_NOREPLACE)`; unsupported filesystems fail closed.
- Extraction uses pinned directory descriptors and `O_NOFOLLOW` traversal.
  Archive symlinks and destination symlinks are rejected, including symlinked
  destination ancestors. No external RAR extractor is invoked.
- KeepExisting skips conflicting items, including a conflicting directory's
  entire subtree; nonconflicting children still merge into existing directories.
- Replacements move originals into a unique private operation directory on the
  destination filesystem. `recovery.jsonl` maps numbered originals to their
  original paths. Failed rollback retains that directory and reports its actual
  filesystem location. Never delete a retained directory before recovery.
- File content is streamed; ordinary file permission bits are restored, not
  setuid/setgid/sticky bits. New directories currently use 0755 subject to umask;
  ownership, directory metadata, timestamps and extended attributes are not
  round-trip guarantees of this safety change.
- This is a Linux `/proc` implementation, not a portable archive backend. It is
  an in-process failure rollback, not a crash/power-loss durable transaction or
  a snapshot/isolation guarantee against concurrent source/destination edits.
  Do not modify the extraction tree concurrently. Archive resource quotas,
  parser fuzzing, adversarial same-user rename races, and GUI/API async lifecycle
  testing are outside this bounded gate.
