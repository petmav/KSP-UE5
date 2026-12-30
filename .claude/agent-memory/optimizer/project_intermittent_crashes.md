---
name: intermittent-crashes
description: A test that crashes "once" - get a rate by running copies side by side; raw pointers where C# has a reference; false counts from Start-Process; tests that relied on the ground anchor
metadata:
  type: project
---

- `transfer` crashed once per complete suite and "passed 11 reruns", so I nearly reported it as a curiosity (WP-FIX-25, 2026-12-30). Six copies at a time,
  ten rounds, gave 11 of 60. Reruns one after the other on an idle PC prove nothing: heap reuse needs load. (Under the one-heavy-run rule: inside
  `heavy_run.ps1`, never beside another build.)
- The cause was the usual one of a port from C#: a raw pointer (`Orbit::nextPatch`) to an object only that reference kept alive. The place to look is where a
  `shared_ptr` is a local and its `.get()` is stored; the reader is somewhere else (UI captions), so the crash names the wrong test.
- PowerShell: `Start-Process -PassThru` has an empty `ExitCode` when the process ends before `.Handle` was read, and empty `-ne 0` is true: "32 of 60 failed"
  with 60 good logs. Count exit codes in bash (`echo $?` to a file).
- Since reaction wheels free the anchor (Part.cs:8686), a landed ship with SAS on is never anchored: it swings out on its legs for about 15 s. A scenario
  that measures it needs that time; before, the anchor froze it in the middle of the swing.

- New limits set from Windows numbers alone failed on Linux three times in one PR; all three were the measurement: `acos` of a float axis with itself gives
  0.007 degrees (use `atan2` of cross and dot), "stands still" asked of a direction nothing holds, a settling time. Trace the motion there before touching a
  limit: `cmake --preset linux-rel` in `core/build/linux-rel` from WSL (cmake is in `~/.local/bin`), two capi programs take 6 minutes with 4 processes.
- A PR that conflicts with main gets no checks at all; `gh workflow run ci.yml --ref <branch>` tests the branch.

**Why:** an intermittent failure looks like bad luck until it has a rate; with a rate the fix can be shown to work.
**How to apply:** first a rate, then a cause, then the same loop again after the fix. Related: [[determinism-faults]], [[sanitizer-runs]], [[shell-quirks]].
