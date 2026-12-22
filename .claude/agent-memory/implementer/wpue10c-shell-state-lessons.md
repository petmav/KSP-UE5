---
name: wpue10c-shell-state-lessons
description: UE component pole-rotation cache trap, no-mesh mirror testing, Unreal/core lock runs
metadata:
  type: project
---

- `SetRelativeTransform` drops moves below 1e-4; `SetRelativeRotationCache` skips when the rotator is equal, which near pitch +-90 is true for different quaternions. Write through `GetRelativeRotationCache().QuatToRotator(q)` plus the `_Direct` setters (`KspShell/KspPartModel.cpp`).
- **Why:** 1,312 gimbal mismatches in the Kerbal X flight came from this.
- The mirror's reduced models have rigs but no meshes, so shell tests need `bBuildEveryPartNode`. No game copy in worktrees: `Parts.StockSweep` fails there with "no game copy".
- Full automation run takes about 2 minutes, but waiting for `.worktrees/.unreal.lock` can take many; run builds and tests in background.
