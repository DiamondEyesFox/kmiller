# Desktop independence and test-isolation release gate

## Accepted requirement
Cody, Discord message 1545640058546294794, 2026-09-04:
KMiller must offer ready-to-run GitHub releases for explicitly supported Linux distributions and existing desktops, without requiring compilation or switching to KDE Plasma. Hyprland is a first-class tested environment. Qt and KDE Frameworks remain permitted; no Qt-only rewrite requested.

Ordinary launch and tests must not unexpectedly mount drives or request administrator authentication. Do not weaken authentication or change the user's global automount settings to pass this gate.

## Active blocker: test-triggered desktop-service activation
Affected headless runs paused pending isolation review. Earlier functional PASS results remain functional evidence, not evidence of side-effect-free execution.

Observed:
- tools/qa_headless.sh run_qa and launch smoke start dbus-run-session before env HOME/XDG overrides. Temporary child directories do not establish isolation for bus-activated services.
- Preserved QA outputs explicitly show KIO workers requesting org.kde.kded6, followed by desktop portal and other service activation.
- System journal readback for 22:30–22:42 local on 2026-09-04 confirms kded6 crashes at 22:32:59 and 22:33:08–09 during the latest testing window.
- Peer investigation in Hermes session 20260904_222002_f923881c reports kded6 mount requests for Windows Filesystem nvme0n1p3 and authentication dialogs disappearing. Full request/module causal chain remains unverified here.

Hypothesis, not yet proven end-to-end: private test buses activate host KDE services using inherited host environment; automounter activation causes device requests and subsequent crashes/session teardown remove prompts.

## Required remediation and verification
1. Isolate the bus daemon and its activated services, not just the app process. Moving env before dbus-run-session alone is not a proven full fix.
2. Inspect and bound service activation, inherited host display/session connections, and access to host device services before another affected run.
3. Establish caller/module/request evidence using a safe sandbox or fake services rather than reproducing unwanted real mounts.
4. Preserve legitimate explicit device mounting in the app; prevent unsolicited mount activity.
5. Test ordinary launch separately from private-bus harness operation on Hyprland and supported desktop environments.
6. Require no unexpected device-mount/auth requests and no service crash cascade, alongside functional suites.

## Verified harness containment — 2026-09-04

Added tools/qa_isolated_session.py and tools/qa_bus_boundary_check.py. Both per-group execution and launch smoke now use the wrapper. Environment is applied before dbus-run-session. The private bus config has no service activation directories or host config includes. Host display/session routes are removed, offscreen rendering enforced, and DBUS_SYSTEM_BUS_ADDRESS points to a nonexistent socket in a newly created private directory. This is a bus/environment boundary, NOT a general filesystem/security sandbox.

Preflight actively verifies kded6 activation returns ServiceUnknown, system-bus connection fails, and host display variables are absent. Full headless QA subsequently passed, including Miller, Quick Look, and ten normal exits. Preserved evidence: /mnt/steamssd/tmp/kmiller-qa.Ad7PQG. Run started 2026-09-04T22:46:50-05:00. Journal query from that time through immediate post-run verification returned no matching kded6, nvme0n1p3, or UDisks mount/authentication events.

No user global automount/authentication settings changed. No installed binary replacement. Native ordinary-launch service activation remains a separate unverified release gate; restricted headless tests cannot establish that behavior. The exact automounter request chain from older runs has not been proven end-to-end.

## PDF preview resolution
The actual right-hand preview-pane regression reproduced the transparency failure. PDFs were routed through Qt's generic image plugin before document rendering; the routing correction and fit-to-pane scaling passed the actual pane test. Cody confirmed "pdf fixed" in message 1545643414920495187. See PDF_PREVIEW_ROUTING_REGRESSION.md.

## Filesystem write confinement — 2026-09-04 23:24 CDT

Cody requires test deletes/overwrites to remain in test folders (message 1545644832284872764). tools/qa_headless.sh now enters tools/qa_filesystem_sandbox.py before fixture creation. Bubblewrap is required; unavailable or failed containment stops execution. The host tree is recursively read-only, with only a freshly generated work directory writable on the host; /tmp, /run, /proc and /dev are private namespace surfaces. No host drive mounting or authentication policy changes. Environment is allowlisted and the private D-Bus boundary remains in use.

Verified protected sentinel overwrite/delete refusal and symlink escape refusal using generated test data only; fixture writes succeed. A false sandbox environment marker is rejected by a read-only-root check before fixtures. Final full headless suite passed, including ten normal-exit checks. Evidence: /mnt/steamssd/tmp/kmiller-safe-8bxfpz_l/run.log and work/evidence/. Earlier pass: /mnt/steamssd/tmp/kmiller-safe-1_ggtgr_/run.log.

Scope: write confinement, not confidentiality or protection against malicious kernel exploits. Direct CTest and direct binary --qa invocations are NOT automatically confined by this launcher; use the wrapper explicitly for future operation tests, or do not run them. Native GUI tests must get a separate bounded setup; no display socket is exposed here. Native conflict/progress/cancel/undo and clean-machine package acceptance remain unverified. All generated evidence retained; no cleanup of old fixtures performed.
