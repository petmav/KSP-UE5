---
name: determinism-faults
description: How to find why two runs of core end in different hashes; the two causes met so far (shared test folders, containers ordered by heap address)
metadata:
  type: project
---

Two sims with one script must end in the same snapshot hash. When they do not, write the state of every frame (parts, bodies, UT) from a small C program over the C ABI and look at the first frame and field that differ; then repeat with pinned ids (`SaveEnvironment::newGuidHashCode`) to separate random ids from addresses.

**Why:** in WP-PERF-1 (2026-12-23) guessing pointed at the new code, and both causes were old: tests sharing a fixed %TEMP% folder (one process loaded the other's `persistent.sfs`: the UT at frame 0 differs, the parts do not), and `std::map<PQ*, ...>` iterated in the destructor of `TerrainColliders`, which decides the Jolt body numbers handed out later (the difference starts in the frame of a separation in orbit, with a few fixed alternatives instead of random values).

**How to apply:** run the case several times alone, then in parallel with and without separate TEMP folders, before suspecting the diff. A loop over a container keyed by a pointer must not create, remove or add up anything. MSVC accepts captures that gcc rejects: run the WSL gcc check on new tests as well. See [[frame-timing]].

`capi.kerbalx_orbit` only PRINTS its STATE_HASH; "Passed" does not mean "hash not moved" (`capi.flight_slice_twin` does compare). In WP-FIX-19 the hash had moved for a whole
day before the final gate showed it. **How to apply:** after every physics change run
`sed -n '/Testing: capi.kerbalx_orbit$/,/end of output/p' LastTest.log | grep STATE_HASH` and compare with the value in the newest STATUS section; write the value down, not "unmoved".
When it moved: take the rules of the branch back one at a time (one patch per rule on a clean, committed tree, only the target `capi_kerbalx_orbit`), a run takes 10 s.
