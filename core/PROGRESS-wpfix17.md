# WP-FIX-17: a part's colliders follow its model

Branch `wpfix17`, worktree `D:/Projects/wt-wpfix17`, built on wpfix15 (PR #125).

- [x] What moves colliders in the stock parts: `tools/wpfix17/collider_motion.cpp` over the unmodded install (353 parts with a readable model); table in STATUS.md.
- [x] Shapes follow the transforms: `ksp/host/moving_colliders.hpp` on `VesselPhysics::SetPartColliderPoses` (compound sub-shapes moved in place, no body made).
- [x] Unit tests `tests/test_moving_colliders.cpp`, host test `capi.moving_colliders` (saves, loads, warps; red without the feature).
- [x] Found on the way: a landed vessel that leaves the rails before the one it stands in fell through that one's floor (`ContactHost`, the placement ray).
- [x] A telescopic ladder that is in cannot be climbed: `capi.retracted_ladder` (red before).
- [x] The game's own bays, by hand: `tools/wpfix17/bays_by_hand.c`; table in STATUS.md.
- [x] Cost: `tools/perf/frame_bench.py --rest / --toggle`; nothing at rest, +0.09 ms a frame while a bay moves.
- [x] A rover on the game's own ramp: carried down and up, at most 0.50 m/s.
- [x] Gates (STATUS.md), PR to main.
