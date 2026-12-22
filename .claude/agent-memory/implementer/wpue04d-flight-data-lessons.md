---
name: wpue04d-flight-data-lessons
description: hosted-flight facts for part window / delta-v / staging tests (craft limiters, SRB throttleLocked, Localizer namespace, pr_review reads commits)
metadata:
  type: project
---

Facts found while gating the flight screen data (2026-12-23).

**Why:** each cost a build cycle in a test or a C ABI file.

**How to apply:**
- Craft files save thrustPercentage (Kerbal 1-5: LV-T45 60, boosters 40): read references from the craft, never assume 100.
- A solid booster's limiter is not in the flight part window (throttleLocked); ModuleRCS thrustPercentage follows symmetry, ModuleEngines does not.
- Part model names keep the suffix (`RCSBlock.v2`); vessel debris orbit lines are listed only in map view (M key).
- A vessel made by staging does have an orbit (StartNewVessels); the older "no orbit" note does not reproduce.
- Localizer is `ksp::KSP::Localization`; C ABI files outside namespace ksp need the full name.
- `pr_review.py` checks `git diff BASE...HEAD`: commit before rerunning it.
- WSL git does not work in a worktree (Windows gitdir path): pass the file list into the WSL script.
