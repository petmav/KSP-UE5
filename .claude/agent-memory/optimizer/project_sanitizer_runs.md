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

A crash seen once on GitHub, passing here (three on 2026-12-24: two were real memory faults, one, `capi.fx_legacy`, stayed unexplained):
- First ask what else ran at that moment and in which folder. Two ctest tests wrote one `persistent.sfs`, because only the PARENT of `saves_dir` counts.
  My 60 repeats had a folder each, so they could never show it. It was a real fault (33 of 40 pairs disturbed each other) but NOT the cause of the
  crash: I had written that chain down as the cause from reading, and 37 runs with a damaged save all ended in rc 1. Reproduce before naming a cause.
- A hosted test that passes says little: `capi.mission` read freed memory and passed. Take the fix out and run it under ASan to prove a player can get there.
- Clean-up between test cases hides product faults (a stale static set to null): prove the product fix with a case of its own.
- A freed `VesselPhysics*`: bindings are replaced lazily, inside any hook that needs one. Look it up again after every call that may run a hook.
- A routine started by an object on a test's stack stays in the process-wide scheduler; it runs when a later case first advances a frame.
- The random order of Windows under Linux: preload Microsoft's `rand`, then ASan sees the same order.
- Values that `VesselPrecalculate::Update` clears are zero after `Tick()`; look at them in a hook inside the tick.
- A new test must run here before it is pushed. Two of mine were red on GitHub because I pushed while local builds were on hold.

WSL: `prlimit --core=1:1` stops the dumps on C: (`ulimit -c 0` does not); valgrind 3.22 dies on a `vmovq` in Jolt built by clang; files written seconds
before a PC stop are full of zeros.

**Why:** the first "run with the fixes" of WP-FIX-16 was worthless because of the stale objects.
**How to apply:** after a sync, check that the number of build steps fits the headers that changed; distrust a new test that is much faster than
its neighbours. Related: [[determinism-faults]], [[flight-fixture-lifecycle]].
