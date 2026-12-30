---
name: gameassets-hardlinked
description: ue5/GameAssets files in worktrees are hard links shared with the main checkout; in-place writes change them all
metadata:
  type: project
---

`ue5/GameAssets` in a worktree can be hard links (link count 2) to the main checkout's files. Copying a partial extraction (`extract_game_assets.py --only ui`) over it rewrote the shared `manifest.json` with the partial one (2026-12-31, restored by merging with another worktree's full manifest).

**How to apply:** extract into the scratchpad, copy only the new files, and merge `manifest.json` entries instead of copying it.
