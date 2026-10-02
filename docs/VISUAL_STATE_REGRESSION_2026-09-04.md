# Pane control-row visual regression — 2026-09-04

Status: bounded pane-row repair passes copied-state geometry and full headless QA; native acceptance pending. Not release approval.

## 2026-09-04 20:36 CDT — pane-row repair
- Replaced pane-owned nested QToolBar with QWidget/QHBoxLayout, preserving selector, right-aligned 150px Search and separate breadcrumbs; May Search behavior unchanged.
- Original copied mainwindow/state retained: containment and row separation pass at 1896x1018 and 900x650. Both rendered captures visually inspected.
- Build passed; CTest 11/11 passed; complete headless QA passed including Miller/Search/Quick Look and ten repeated normal exits (KIO process-worker mode, isolated HOME/XDG).
- Evidence: repo `releases/evidence-pane-row-20260904/after/`; build `build-rc2-20260904/kmiller`. Offscreen verification is not native user acceptance or a fresh release packet. No install, commit, publication or live settings mutation.


## Scope

Retain Miller columns and Quick Look, recent data-safety repairs, live settings, and existing design. User requested consulting older working versions before fixing visual defects. No commit/publication or new installed replacement in this visual repair phase.

## Observations and controlled evidence

- Native RC2 screenshot: `/home/diamondeyesfox/.claude/vision/kmiller_20260904_192931.png` (1896×1018). Selector and breadcrumb occupy the same row; Search clips at the right edge.
- Indexed March 26 working screenshot shows separate selector/Search controls and deep Miller navigation. Its narrow Places sidebar shows that sidebar width alone is not evidence of a new regression.
- Public tag v5.25.4 was built separately at `/mnt/steamssd/tmp/kmiller-visual-baseline-5.25.4`. Original rebuilt binary retained as `build/kmiller-uninstrumented`. Only main.cpp screenshot instrumentation was subsequently added: QTimer, window resize, QWidget::grab, normal application exit. No pane layout code was modified in this historical build.
- Baseline + copied real settings: `/mnt/steamssd/tmp/kmiller-baseline-copied-state/baseline.png`; SHA256 `b19a78b556f3a14e7db582b435e828b61e61b1c78e048f0f8c93d59dfab7f2a3`.
- Baseline + identical copied settings with only `mainwindow/state` removed: `/mnt/steamssd/tmp/kmiller-baseline-state-isolation/without-state.png`; SHA256 `2e575054f7ed6b9e52f56661af05c5cc742f240b29829cb4c6540c548c00c015`.
- Both baseline captures use 1896×1018, same fixture, current linked libraries, offscreen Qt and `KIO_ENABLE_WORKER_THREADS=0`. Both processes exited normally. Offscreen icon/theme differences must not be presented as native visual parity.

## Result

The saved-state baseline reproduces overlapping controls; removing only copied main-window state restores a separate row and visible Search field. Thus reverting to public 5.25.4 alone does not solve this issue. Source uses nested QToolBar for ordinary pane controls, exposing it to QMainWindow state restoration. Visibility-only checks do not prove correct geometry or containment.

## Updated baseline finding: April 30 release, May 2 qualified checkpoint

The March-only inference below is superseded for overall release acceptance.

- **April 30: accepted release baseline `v5.25.4`, commit `46faddb125766dfff2e477f33387ee93921d3296`.** Raw Codex session `019de032-a008-72d2-b6e0-5a81170a2834`: user line 488 "finished and hit write report"; tool line 504 preserves the full manual QA report, including passed Search and View Consistency; user line 528 "okay, we can mark that as completed"; line 548 "this sounds good"; line 557 "proceed, then we should start work on the next version, where we do the pane cleanup and other daily driver gaps you mentioned yesterday". Git confirms the release commit April 30 16:36:31 CDT. The raw tool result preserves the report contents independently of the current report file.
- **May 2: newer qualified working checkpoint, not all-green release acceptance.** Surviving `Downloads/Kmiller Testing Folder/KMiller QA Report 20260502-183238.md` records manual View Consistency pass but Search fail. Raw Codex `019deaed-e1ab-71d0-baf3-7427a7faaa22` user line 686 says only search was weird; line 1178 "that looks close enough" with remaining focus concern; line 1254 "its fine, i trust the small fix, whats next"; line 1353 approves wrapping up/documenting. Committed development endpoint `e4f2520` is dated May 2 19:13:24 CDT; trust in a subsequent small fix is not personally retesting that exact final commit.
- Later checked June launch-failure discussion, July 22 regression/repair discussion and August completion planning do not establish newer unqualified release acceptance. This is scoped source coverage, not a claim to have exhausted every possible archive.

Use April 30 as the accepted release reference and May 2 as a later qualified UI checkpoint. March's persistence commit introduces the vulnerable mechanism but does not establish that the user-visible defect already occurred then: accepted later states exist, while current settings/libraries differ from historical runtime.

## Earlier visual statements and introduction lead (historical search)

Targeted role-aware search of the existing historical conversation index, followed by raw surrounding-message inspection (not an exhaustive new project archaeology):

- February 14, 2026 21:21 CST: Cody said "its back to how it was now and looks perfect" after rollback of a Quick Look stacking experiment. Codex raw rollout `019c5e22-2165-71a0-a8e3-a5da99af0e09`, line 6586. This accepts that restored state, not later builds.
- March 26, 2026 02:41 CDT: Cody said "okay it looks good! now whats missing to bring it up to parity with other daily driver file managers to reach what people expect from a basic fm?" immediately after installation of a selective feature recovery. Claude raw session `98f37ff5-1d86-4fe7-9d78-8a5b6d7ee4d1`, line 1005. Strongest later broad visual-acceptance statement located in this search; exact installed snapshot still needs pairing.
- Same session line 2418 records a worker adding main-window persistence around 05:14 CDT. Git commit `c8c0c640a2e710b4a6a27920fb5fd9498872c281` at 05:45:26 CDT adds `saveState()` / `restoreState()` to MainWindow; verified ancestor of current HEAD. This is a strong introduction candidate for the saved-toolbar-state defect, not yet a tested first-bad revision under historical libraries/state.
- The 05:22 graphical complaint in that session (line 2596) must NOT be conflated with the toolbar defect: surrounding discussion and repair concern forced Miller column widths. User later says "that looks more correct" (line 2714), a qualified statement rather than blanket acceptance.
- May 2 feedback "that looks close enough" immediately retains a Search focus complaint; it is not whole-UI acceptance. Later broad praise hits in mixed sessions were unrelated applications.

Next attribution gate: compare `c8c0c64` and its parent with the same saved state and same rendering environment. Separate introducing the vulnerable source path from the unknown date the user's problematic state was first generated. Keep toolbar overlap, historical column-width regressions, scrollbars, and icon/theme regressions as distinct issues.

## Repair acceptance

- Keep the existing controls and workflow; prevent main-window toolbar restoration from corrupting the pane control layout.
- Verify actual row geometry, containment and non-overlap, not just isVisible().
- Test original copied state, synthetic legacy state, resize and subsequent save/relaunch.
- Render and inspect fixed result; keep offscreen geometry evidence distinct from native desktop acceptance.
- Run full existing CTest and headless QA before promoting any rebuilt candidate.
- Do not reset live configuration as a substitute for fixing source behavior.
