---
name: determinism-faults
description: How to find why two runs of core end in different hashes; the two causes met so far (shared test folders, containers ordered by heap address)
metadata:
  type: project
---

Two sims with one script must end in the same snapshot hash. When they do not, write the state of every frame (parts, bodies, UT) from a small C program over the C ABI and look at the first frame and field that differ; then repeat with pinned ids (`SaveEnvironment::newGuidHashCode`) to separate random ids from addresses.

**Why:** in WP-PERF-1 (2026-12-23) guessing pointed at the new code, and both causes were old: tests sharing a fixed %TEMP% folder (one process loaded the other's `persistent.sfs`: the UT at frame 0 differs, the parts do not), and `std::map<PQ*, ...>` iterated in the destructor of `TerrainColliders`, which decides the Jolt body numbers handed out later (the difference starts in the frame of a separation in orbit, with a few fixed alternatives instead of random values).

**How to apply:** run the case several times alone, then in parallel with and without separate TEMP folders, before suspecting the diff. A loop over a container keyed by a pointer must not create, remove or add up anything. MSVC accepts captures that gcc rejects: run the WSL gcc check on new tests as well. See [[frame-timing]].

**Two outcomes, each stable (WP-FIX-20, 2026-12-24):** a leg that ends differently after another game in the same process points to a static that outlives the game's bodies, vessels
or parts (KSP's bodies live as long as the program, ours go with `GameHost`). First look for "threw:" in the log of the frame loop: it catches exceptions and skips the rest of the tick, so
freed memory shows as "bad allocation" in one fixed frame and a small shift in one number. Print all lines: the capi tests' log callbacks stop after 20. An hour went into the frame clock
because a doubled resource rate looked like "0 steps, then 2".

`capi.kerbalx_orbit` only PRINTS its STATE_HASH; "Passed" does not mean "hash not moved" (`capi.flight_slice_twin` does compare). In WP-FIX-19 the hash had moved for a whole
day before the final gate showed it. **How to apply:** after every physics change run
`sed -n '/Testing: capi.kerbalx_orbit$/,/end of output/p' LastTest.log | grep STATE_HASH` and compare with the value in the newest STATUS section; write the value down, not "unmoved".
When it moved: take the rules of the branch back one at a time (one patch per rule on a clean, committed tree, only the target `capi_kerbalx_orbit`), a run takes 10 s.

**Outcome (WP-FIX-19):** the cause was one part, the Poodle of the Kerbal X: the colliders of BOTH bell variants counted in its tensor. A part's tensor comes from its colliders, so any
change of which colliders count moves the orbit flights. Check a claim about stock parts against the real models before it goes into STATUS (a reduced model or a cfg does not tell which
object has a collider).

**Two hosts of one game (WP-UE-32, 2026-12-30):** Unreal and its ctest twin ended differently although the ship was equal to the last bit. `UnityEngine.Random` is ONE generator for
music, asteroids, scatter and effects, and the snapshot hash covers asteroids. The music draws every frame above 70 km, playing or not, so a host without `kspcore_audio_update`
gets other asteroids.
**Why:** the search took an afternoon because the first "Unreal" dump was the twin's own file (same environment variable, and Unreal still had the old core, see [[unreal-builds]]).
**How to apply:** compare the generator's state per frame first; then list every per-frame call the shell makes (`UKsp*Subsystem::Tick`) and ask which the twin leaves out.
