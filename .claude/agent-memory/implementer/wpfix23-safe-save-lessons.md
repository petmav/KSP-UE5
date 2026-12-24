---
name: wpfix23-safe-save-lessons
description: WP-FIX-23 (atomic saves) traps - doctest ternary in CHECK_FALSE, new std::function seams fail tools.wpfix20_unset_hooks, host test save folder
metadata:
  type: feedback
---

- `CHECK_FALSE(cond ? a() : b())` in doctest decomposes wrongly (fails with empty values): assign to a bool first.
- Any new `std::function` seam in `core/include` fails ctest `tools.wpfix20_unset_hooks` until listed in `core/tools/wpfix20/unset_hooks_allowed.txt` (free function: bare name, no `dotnet::` scope). Run `python -I core/tools/wpfix20/unset_hooks.py` before the gate.
- `capi_host.c` flies in save folder `host_gate_2` (it calls kspcore_game_new twice).
- All user files are written by `dotnet::WriteFileSafe` / `CopyFileSafe` (safe_file.hpp); do not add `fs::copy_file` or `fopen("wb")` for saves or crafts.

**Why:** each cost a queued rebuild (15 min wait per turn on a shared PC). **How to apply:** when writing tests or adding test seams.
