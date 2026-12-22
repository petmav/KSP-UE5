---
name: wpue11c-terrain-data-lessons
description: Pitfalls when regenerating terrain data and comparing old against new builds (shared Temp, StockMaps, quadtree reference)
metadata:
  type: project
---

- `%TEMP%` is shared with parallel agents: a script named `syn.sh` was overwritten by another agent. Put helper scripts in a per-branch subfolder.
- A before/after build (swap `pqs_prefab_data.cpp` for the old one) leaves old binaries in `core/build`; `StockMaps` lives in that file, so
  the real-map colour test then fails. Rebuild before running any test.
- `tools/wp12/pqs_reference.py` has its own PQS settings (`apply_lod_fields`); new prefab fields must be read there too, then delete
  `height_oracle.json` and regenerate.
