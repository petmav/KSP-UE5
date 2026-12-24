---
name: wpfix22-craft-list-lessons
description: Part renames are process-global and set up by KSPUpgradePipeline::Init; tests that read old stock crafts must call it themselves
metadata:
  type: project
---

Old part names (16+ stock preset ships) resolve through a process-global table filled by `KSPUpgradePipeline::Init()` (the game does it at the main menu).

**Why:** a doctest case passed in random-order runs and failed only in its ctest shard, because another case had to run first to register the renames.

**How to apply:** any unit test that reads stock `.craft` files calls `ksp::KSPUpgradePipeline::Init()` itself. Run the ctest shards, not only the random orders. KSP's template mass excludes crew (PartLoader.cs:1282-1292) when writing an independent craft mass reference.
