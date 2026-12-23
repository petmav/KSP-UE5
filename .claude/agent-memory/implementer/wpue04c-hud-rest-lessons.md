---
name: wpue04c-hud-rest-lessons
description: WP-UE-04c lessons (hosted flight gaps for target vessels, check_cites next-line rule, incremental ninja wrapper)
metadata:
  type: project
---

- Hosted flight (2026-12-23): a vessel made by staging has no orbit (sma 0, obt_velocity 0) even while loaded, and dropped
  vessels survive `kspcore_game_new` in the snapshot. Belongs to `game_host.cpp`.
  **Why:** target-vessel markers look broken (90 deg, NaN) although the view-model is right.
  **How to apply:** fix in the host before gating anything live against a dropped stage; verify it is still so first.
- `check_cites.py` takes the symbol from the code line under the cite: a comment starting `// X.cs:N` above a plain statement
  fails `pr_review`. Write "text, X.cs:N" for statement cites, or add a NAME_ALIAS for renamed ports.
- Iterating on one ctest: a ps1 with Enter-VsDevShell + `ninja <target>` in `core/build/RelWithDebInfo`, then run the exe with
  the arguments from `Testing/Temporary/LastTest.log`, is far faster than `run_tests.ps1`.
