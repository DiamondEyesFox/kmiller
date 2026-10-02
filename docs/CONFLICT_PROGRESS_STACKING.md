# Conflict / fallback progress stacking — 2026-09-04

## 2026-10-01 — accepted and installed
Cody confirmed in Discord message `1555147408021917759` that the overwrite/conflict dialog is now the top window. The exact tested candidate SHA256 `bdab9c9939eda3a237987dbb224346460bfd1b637c8d530508cbdc4b5fbddd99` was installed at `~/.local/bin/kmiller`; prior binary backup `/home/diamondeyesfox/.local/bin/kmiller.backup-stacking-20261001-042300`. Installed PID `1182281` mapped visibly on workspace 1. The canonical dirty checkout contains the accepted source/test/doc delta. No commit, tag, push or publication.

## 2026-10-01 — pre-map third candidate
The rejected post-exposure transient-parent reset was removed. Copy jobs now receive a specialized `WidgetsAskUserActionHandler`: when KIO asks a rename/conflict question, the handler shows the exact `KWidgetJobTrackerPrivate::ProgressWidget`, waits for its `QWindow` to become exposed, and only then delegates conflict-dialog creation back to KIO. This preserves KIO's dialog, result and cancellation behavior while ensuring the Wayland parent exists before the child's initial map.

Native red contract `/mnt/steamssd/tmp/kmiller-native-safe-9p43sbe6/native.log` failed both data rows because conflict first-show preceded progress exposure. Native green contract `/mnt/steamssd/tmp/kmiller-native-safe-rvozz3nh/native.log` passed 4/4. Parsed wire evidence found four `File Already Exists` to `Copying` parent edges; every progress surface's first buffered commit preceded the conflict `xdg_toplevel.set_parent` request. The test also requires zero transient-parent changes after conflict visibility.

Full build and CTest 11/11 passed. Confined headless QA passed 15 functional groups, ten normal-exit repetitions and launch smoke at `/mnt/steamssd/tmp/kmiller-safe-lo5digdp/run.log`. Protected visual candidate `/mnt/steamssd/tmp/kmiller-native-safe-3_ayuxv4` uses binary SHA256 `bdab9c9939eda3a237987dbb224346460bfd1b637c8d530508cbdc4b5fbddd99`. No install, commit or publication; visual stacking acceptance remains Cody's gate.

## 2026-09-05 00:20 CDT — second candidate rejected; native protocol diagnosis
Cody again reported progress above conflict (1545661339454935081). Confirmed current PID 2602825 and both native dialogs. Production patch loop stopped; no further FileOpsService edits in this diagnostic pass.

Added diagnostic-test mode to protected native launcher, enabling WAYLAND_DEBUG=client for the existing synthetic regression binary. First attempt /mnt/steamssd/tmp/kmiller-native-safe-4pbjy9mq timed out before conflicts due to worker-socket creation failures. Retried with short private /tmp runtime paths; /mnt/steamssd/tmp/kmiller-native-safe-v0ftgjju/native.log completed with exit 0. Those passing Qt assertions still do NOT establish visual stacking.

Wire evidence: eight xdg_toplevel.set_parent requests across two scenarios. In each, both conflict windows and progress windows name the MAIN window as parent (first case #45, second #74). No conflict-to-progress request or later reparent request appears despite the asserted Qt transientParentChanged signals. Thus this run establishes failure to deliver intended relationship, NOT compositor rejection of a correct relationship. Initial conflict mapping precedes progress mapping; Qt's later property changes did not update the wire relationship.

Both candidates remain rejected/uninstalled/uncommitted. Proposed next approach requires ensuring progress's native parent surface is mapped before conflict's initial shell-surface creation, rather than after-the-fact QWindow pointer updates. No implementation/acceptance claimed. Preserve default focus/compositor policy and existing safety sandbox. Native wire assertion must precede another user acceptance trial.



## 2026-09-05 00:03 CDT — first stacking candidate rejected; bounded follow-up
Cody reported "progress still above" (1545659513972195419). Confirmed dialogs belonged to new PID 2558315. Prior Qt parent assertions did NOT establish native z-order; first candidate failed native acceptance.

Wayland xdg-shell specifies that an unmapped transient parent is equivalent to null. Since progress maps after conflict, this is a source-supported timing hypothesis, not a captured protocol trace. Follow-up re-sends the conflict's transient-parent relationship once after progress exposure (queued), with no raise/activate/focus calls or always-on-top. Guard avoids continuous reparenting.

Build, expanded tests asserting exactly two transient-parent notifications (clear/rebind) after exposure, both cancel handlers/two jobs/file preservation, and full confined headless QA pass. Logs: `/mnt/steamssd/tmp/kmiller-safe-mnpejt0n/run.log`, `/mnt/steamssd/tmp/kmiller-safe-66f7awh1/run.log`. No native visual success claimed. Fresh protected trial `/mnt/steamssd/tmp/kmiller-native-safe-irpgl6cf`, PID 2602825 mapped workspace 6; live settings unchanged. Await Cody's second native check. If rejected again, stop iterative patches and instrument native protocol/compositor behavior before further changes. No install/commit/publication.



## Contract
Cody requested conflict above its associated progress window only. Preserve compositor focus policy. No global rules, focus grabbing, or always-on-top flags.

## Source finding
KDE KIO 6.28's dynamic tracker creates the fallback widget synchronously; KWidgetJobTracker shows it after 500 ms. KIO's standard conflict handler uses KJobWidgets::window(job) for its QWidget parent. Previously KMiller associated that job with its main window, leaving the independently created fallback progress dialog outside that parent hierarchy.

Sources inspected: KDE/kio v6.28.0 `src/widgets/kdynamicjobtracker.cpp`, `widgetsaskuseractionhandler.cpp`; KDE/kjobwidgets v6.28.0 `src/kwidgetjobtracker.cpp`, `kwidgetjobtracker_p.h`; installed KJobWidgets headers.

## Bounded implementation
FileOpsService snapshots top-level widgets across synchronous copy/copyAs/move/trash construction and recognizes only the single newly created `KWidgetJobTrackerPrivate::ProgressWidget`. The KDE tracker is not replaced. Notification-based operation remains on the default path. Absent or ambiguous recognition retains default behavior, never guesses by title, focus, or currently active window. The class-name guard is version-sensitive; no private headers or object-layout access used.

The fallback progress QWindow is transient for the app window (no QWidget ownership change). KJobWidgets associates the exact job with that progress widget, so standard KIO conflict/skip dialogs become its descendants. Association falls back to the original owner when progress is destroyed. No raise/activate/focus call or always-on-top flag added. Framework conflict choices/cancellation code is unchanged.

## Verification
- Build `cmake --build build-rc2-20260904 --parallel 4`: passed.
- Dedicated real-widget test: `tests/duplicate_operations/dialog_stacking_test.cpp`, target `kmiller_dialog_stacking_test`.
- Both conflict-Cancel and progress-Cancel handlers tested with two simultaneous KIO copy jobs. Asserts distinct per-job progress parents, native transient hierarchy before/after delayed progress show, no always-on-top flags, dialog cleanup, and unchanged original bytes.
- Result: 4 QtTest passes (includes setup/cleanup), no failures/skips. Evidence `/mnt/steamssd/tmp/kmiller-safe-sfe4eaj7/run.log`. Offscreen backend warnings and missing applications.menu are retained; no claim of visual acceptance from these checks.
- Full confined headless QA passed, including ten repeated exits: `/mnt/steamssd/tmp/kmiller-safe-w3wy92ba/run.log`.
- New native protected trial: `/mnt/steamssd/tmp/kmiller-native-safe-46n4bo4j`; PID 2558315 mapped on workspace 6. Original live config hash unchanged, protected sentinel unchanged. Await Cody's compositor stacking confirmation.
- No install, commit or publication; older windows are older builds.

Re-run dedicated test safely from repo root:

```sh
python3 tools/qa_filesystem_sandbox.py /usr/bin/bash -c 'python3 /mnt/steamssd/Documents/Development/kmiller/tools/qa_isolated_session.py "$KMILLER_QA_SANDBOX_ROOT" timeout -k 5s 40s /mnt/steamssd/Documents/Development/kmiller/build-rc2-20260904/tests/duplicate_operations/kmiller_dialog_stacking_test'
```

The dedicated test intentionally enables job UI inside the private bus/filesystem sandbox. Do not run it on the live host bus. Native pointer-click cancellation and visual z-order remain separate from invoking real widget cancellation slots in an offscreen regression.
