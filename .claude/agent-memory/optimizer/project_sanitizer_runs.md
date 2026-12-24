---
name: sanitizer-runs
description: Running the core under ASan/UBSan in WSL - stale objects after rsync, reports ctest does not show, costs, and what a "pass" is worth
metadata:
  type: project
---

The preset `linux-asan` (WP-FIX-16, 2026-12-24) builds the core with clang's ASan + UBSan in WSL; README "Sanitizer run" has the commands.

- Copy the worktree with `rsync --checksum` WITHOUT `-t`/`-a`. With `-a` a file edited while a build was running keeps a time stamp older than its
  object, ninja skips it, and the program is a mix of old and new code that still links. It showed only because a new test "passed" in 0.03 s.
- ctest says "passed" although there are reports (`-fsanitize-recover=address`, `halt_on_error=0`): read the `san.*` files.
- Cost at -j3: full build 27 min and 10 GB, all `capi.*` 8 min, unit shards and the rest 21 min.
- Many objects die only at a scene's end or in `exit()`, so end tests in every scene, and also once without destroying the sim.

Patterns behind the real faults it found (look for these when reading new code):
- A holder that listens to `onPartDie` only. A part unloaded with its ship, or deleted in the editor, is freed without `Part.Die`. Use `UnityLink` /
  `VesselLink` / `Part::IsLive`, or a hook in the destructor.
- A test like `o == nullptr || o->destroyed`: the flag lives in the memory that may be freed.
- An answer to a question (popup callback) that captures `this`: the player may answer after the part is gone.
- A `const std::string&` argument that belongs to the object the function destroys.
- `static std::vector<unique_ptr<...>>` owners: `exit()` with the sim alive destroys them after the lists their contents unregister from (`*new X`).
- Other agents fix the same faults at the same time: compare with the open branches before every fix, not only at the start.

**Why:** the first "run with the fixes" of WP-FIX-16 was worthless because of the stale objects.
**How to apply:** after a sync, check that the number of build steps fits the headers that changed; distrust a new test that is much faster than
its neighbours. Related: [[determinism-faults]], [[flight-fixture-lifecycle]].
