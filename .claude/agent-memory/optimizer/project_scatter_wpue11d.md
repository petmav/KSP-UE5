---
name: scatter-wpue11d
description: Terrain scatter (trees, grass, rocks) in the hosted flight and in Unreal; what to know before touching PQS streams, hosted-flight comparisons or instanced drawing
metadata:
  type: project
---

- **A scene keeps traces of the one before it.** Two hosted flights from the same save differ in the last digits when the scenes before
  them differ. Compare state hashes only between flights that follow the same scene (`capi.scatter` flies a throwaway first). A difference
  "with and without X" is not X's fault before that is excluded.
- **PQS needs a clock**: without `sphere->realtimeSinceStartup` the target speed is 0 / 0 and everything with a `maxSpeed` stays empty.
- **Where trees stand depends on the build order** (PQSLandControl.cs:850 clears only positive sums; negative densities carry over). A
  sphere started at a place and a flight that jumps there do not show the same scatter. That is KSP's rule, not a bug to fix.
- **Places with each kind** (hosted flight, Kerbal 1 set down, density 0.5): trees 40.37 -59.59; pines 40.37 -119.59; cactus 0.37 -139.59;
  a wood of 385 quads -39.63 60.41; Mun rocks 5 30. No Kerbin boulders in a 10 x 20 degree grid.
- **Snapshot lists are delivered once**: `kspcore_scene_loaded` makes a snapshot too. Read the added / removed lists right after it.
- **Hosted hops do not make quads disappear** (ground quads stay up to 53 km of altitude); use the sphere's own test for that.
- **Unity scatter shaders**: "Aerial Cutout" and "Diffuse Wrapped" lay `_Color` over the texture by `_Color.a`; the cut is `_texCutoff`, not
  `_Cutoff`. The Standard shader lays `_BumpMap` with `_MainTex`'s tiling.
- **A third of the scatter is off the drawn ground by KSP's rule** (PQSLandControl.cs:452-459 against the diagonal of PQS.cs:1646-1651). A
  check "stands on the triangle below" fails for exactly that third. Measure the distance to the rule's lines instead.
- **Unreal tests that load many scenes grow by 1.4 GB per scene** (26 GB in one run) because a test holds the engine's loop: no render frame
  ends, and D3D12 frees pages only in `RHIEndFrame`. `FKspTestWorld` ends frames in `Tick` and when it closes; a test that loads several
  scenes in one world also calls `CollectGarbage` and `EndRenderFrames()` before each load (`Shell.SceneFlow` does not: 17 GB). To find
  such a cause: run with `-llm` and print the tags that grew (here `D3D12AllocatorUnused`), with and without your feature, per frame and per load.
- **A game module with 32 or more sources (generated ones count) becomes a unity build**, and equal helper names in anonymous namespaces then
  collide. After adding files, look for C2084 / C2264 in files you did not touch. `KspShell` has `bUseUnity = false` for that reason.
- **UBT can say "Target is up to date" with a new source file in the folder**: touch the module's `Build.cs`, then check that the log compiles it.
- **`FKspShot::Take` takes the vertical field of view** (60 degrees = focal length 623.5 pixels at 720 lines). Small objects cover a handful of
  pixels at 300 m: look for a change where the object is projected, not for a share of the picture.
- **Instances are floats relative to their component**: the component has to stand near them (`RebaseDistance` 5 km = 0.03 cm).
