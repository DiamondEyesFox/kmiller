# Duplicate operation coordinator regression harness

Runs the real `PaneFileOperationCoordinator.cpp` against asynchronous fake `KJob`s.
The real `FileOpsService.cpp` is linked for production-call compatibility, but all
nonempty operation lists inject fake jobs: no filesystem operations, job UI,
user configuration, or D-Bus services are exercised. Uses QCoreApplication.

## Standalone

From the repository root:

```sh
cmake -S tests/duplicate_operations -B tests/duplicate_operations/build -DCMAKE_BUILD_TYPE=Debug
cmake --build tests/duplicate_operations/build --parallel 2
ctest --test-dir tests/duplicate_operations/build --output-on-failure
```

## Top-level CMake integration

Inside the existing `if(KMILLER_ENABLE_TESTS)` block, after `enable_testing()`:

```cmake
add_subdirectory(tests/duplicate_operations)
```

The subdirectory finds Qt6 Test/Widgets and KF6KIO, defines target
`kmiller_duplicate_operations_test`, and registers CTest
`kmiller_duplicate_operations`. No top-level CMake changes are made by this slice.

## Contract and coverage

- `DuplicateResult.total` is the number attempted, not the number originally
  queued. `total - failures` remains the successful count for existing callers.
- A canceled job counts as one failed attempt and terminates the batch immediately.
  Unattempted operations are neither failures nor successes.
- First error text is retained. Empty cancellation text receives a useful fallback.
- An injected factory must return an already scheduled job that emits `result`
  asynchronously, like KIO's copy factory; the coordinator does not call `start()`.
- Success, ordinary errors continuing, all errors, cancellation first/middle, and
  error followed by cancellation assert exact launched URL pairs and counts.
- Context destruction suppresses callback/next launch even when the job survives
  and subsequently emits its result.
- Weak capture probes verify state release after completion, cancellation, and
  context destruction. Fake jobs intentionally remain alive after result, so
  cleanup cannot accidentally rely on job auto-deletion.
- Empty input, null context, null job factory results, and empty callback are covered.
- This tests coordinator control flow, not real KIO conflict dialogs, partial-copy
  filesystem behavior, or GUI cancellation affordances.

## Sanitizers

```sh
cmake -S tests/duplicate_operations -B tests/duplicate_operations/build-asan \
  -DCMAKE_BUILD_TYPE=Debug \
  '-DCMAKE_CXX_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer' \
  '-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined'
cmake --build tests/duplicate_operations/build-asan --parallel 2
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
  ctest --test-dir tests/duplicate_operations/build-asan --output-on-failure
```

Verified normal and ASan/UBSan/leak-detection builds on the installed Qt 6.11.1 /
KF6 toolchain: CTest 1/1 passed in both; direct QtTest output reports 13 passed,
0 failed (including init/cleanup).
