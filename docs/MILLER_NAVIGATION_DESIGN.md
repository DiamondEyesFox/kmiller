# Miller navigation design

Accepted design: Cody, 2026-09-04. Implementation/acceptance pending for the new navigation build; the installed pane-row repair is separate.

## Product choice
KMiller's normal local Miller view is a persistent filesystem-rooted browser. Its first logical column lists `/`. Navigating to a directory selects and reveals its lexical path within that chain rather than replacing the browser root. This serves frequent keyboard-driven switching between `/home` and mounted storage under `/mnt`.

Browser root, current location, focused column, and visible horizontal viewport are distinct. Ancestor columns can scroll out of sight but must remain reachable. The count of logical columns is not the count fitting on screen; the former 20-column ancestor-eviction policy conflicts with this design.

## Interaction contract
- Startup, sidebar, breadcrumb, typed path, new tab and history destinations share the local path-chain model.
- Selecting another directory in an earlier column preserves its prefix and replaces only downstream columns.
- Navigating to an ancestor preserves columns through the target and closes descendants. Merely focusing an earlier column is not a new branch selection.
- Preserve proven Left/Right, Up/Down, type-to-select and column-focus behavior. Left returns toward `/`; at `/` it stops safely. Right enters the selected directory.
- Reveal the focused column in the horizontal viewport without deleting ancestors or making the window grow to fit the full path.
- Preserve useful width/vertical-scroll/selection state in surviving columns.
- Actions target the selected items in the active column, not stale selection in a deeper column. Empty-space actions target that column's directory.
- Back/Forward replay navigation without adding history entries. Preserve useful context where available; do not claim exact scroll/selection restoration without testing it.
- Search and Trash are separate presentations. Leaving Search restores local Miller context.
- Preserve current symlink-following policy and lexical path semantics; do not silently resolve aliases to a different visible ancestry. Unavailable locations must fail safely.

## Acceptance boundaries
Regression protection covers seven-plus and greater-than-twenty levels, narrow/wide windows, pointer/keyboard branches, entry routes, Search exit, file-operation targeting, preview interaction and missing/symlink paths. Tests run in disposable fixtures, never by disconnecting live mounts or deleting user data.

CUA verifies native interactions where supported. A CUA delivery refusal or failed background input is not evidence of an application bug; true keyboard acceptance requires key delivery, not substitute accessibility invocation. Native appearance approval and installed promotion remain separate from automated gates.

## Non-goals
No CUA/desktop upgrades, new automatic filename-fit policy, exact imitation of every Finder version, virtual-filesystem redesign, or unrelated file-operation changes in this slice. No installation/publication without acceptance.
