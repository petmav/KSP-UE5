---
name: wpue43-flight-panels-lessons
description: Unreal flight panel work (WP-UE-43) - fresh worktree build, test-group config clash, command timing, gallery window
metadata:
  type: project
---

- A fresh worktree: build only the six project modules with `build.ps1 -Module`, then copy the two `UnrealEditor.modules` from another worktree (engine files stay untouched).
- A UE test that starts a flight must call `FKspGame::Shutdown` when the configuration differs, or it fails when run after another group (see `FOutside` in KspEvaTests).
- A panel click that goes to another shell host must be applied before that host's Update, or it lands a frame late.
- Core's portrait gallery shows only its window (often 2); tests scroll with `portraits_right` before pressing a hidden kerbal's button.
- `FString::Printf` needs a literal format: no ternary between two `TEXT()` formats.

**Why:** each cost a build-and-test round (each waits for the PC-wide turn).
**How to apply:** UE shell packages with their own automation tests.
