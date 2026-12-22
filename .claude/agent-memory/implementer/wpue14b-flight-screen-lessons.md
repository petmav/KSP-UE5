---
name: wpue14b-flight-screen-lessons
description: WP-UE-14b lessons - bisect a hosted-flight change with a small C program, dead-vessel tests that pass on nothing, prefab object names, Slate pictures from a headless test
metadata:
  type: project
---

# WP-UE-14b: flight screen (burn, target, orbit lines, switch, part window)

**A red Unreal test after core merges: reproduce it without Unreal first.** A 60-line C program on the C ABI (launch, keys per frame, print
parts / events / rows) runs in 3 s against `core/build/RelWithDebInfo/kspcore.lib`. For the bisect: `git archive <sha> core/...` into the
scratchpad, configure with `-DKSPCORE_BUILD_TESTS=OFF -DKSPCORE_BUILD_DEV_TOOLS=OFF`, build target `kspcore` (2 to 5 min with ccache), link the
same program. No worktree and no Unreal build needed. End such a program with `kspcore_sim_destroy` and `kspcore_game_shutdown`, or it crashes at exit.

**Do not stop at "the merge changed it".** `Hud.FlightReadouts` broke because decouplers now push (#88, right by the C#): the boosters tip into the
core stage. The size of the force was right, but only measuring the boosters' radial speed and tilt showed that the direction was right too
and that a later staging alone would not save the vessel. The first fix (stage at frame 200) would have failed at frame 243.

**A destroyed vessel makes HUD comparisons pass on nothing** (0 rows equal 0 rows). Assert that the vessel still has parts at the end.

**Hosted flight facts**: the vessel switch command leaves the map by itself; after a decouple both vessels share one pixel in the map, so a
click must look under the active vessel's icon; dropped stages are debris, which the map filter hides at first.

**Prefab object names are not body names**: KSP's object for Eeloo is called `Eloo`. `harness/golden/serialized/celestial_bodies.serialized.json`
has `_gameObject` and `bodyName` side by side.

**MSVC C2487**: in a class with an API macro, write one `static constexpr` member per declaration.

**Pictures of Slate widgets in a test**: `FWidgetRenderer` (module UMG) draws the live HUD / map / window stack to a render target when the test
runs with `-Render`; save under `ue5/Saved` only (game textures). It shows the exact state the test is checking.

**Merge main before writing down a core fault.** One of the two warp faults of this package was fixed by #91 while the package ran; only the run
after the merge showed it. A test that accepts "works, or fails in the known way" hides both the fix and the next fault: make it strict at once.

**Slow builds and starts**: an editor that hangs after `TurnkeySupport` waits for the UnrealBuildTool lock (`Build.bat -Mode=ValidatePlatforms`).
Compilers with no CPU use page in the shared PCH from the hard disk: read the file once with `dd`. "Ran out of memory" in a test log is the
machine's commit limit, not the test: wait for 14 GB free commit and run again.

**Edit scripts**: assert that each replacement matches once, and look at `git diff` before starting a build. One of mine stopped at its first
assertion and the build that followed would have run on the old sources.
