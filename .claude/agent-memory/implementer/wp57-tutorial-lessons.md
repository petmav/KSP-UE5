---
name: wp57-tutorial-lessons
description: scripted-player flight tests (tutorials) - reduced models needed, SAS unstable under thrust on a light upper stage, restore pilots from git not from scratch backups
metadata:
  type: project
---

- Hosted flight tests from stock saves need reduced part models (`core/tools/wp57/reduce_models.py`): without them parachutes fail in OnStart and give no drag.
- Seen 2026-12-30: the B_goForOrbit upper stage in vacuum with SAS on and throttle >= 0.2 swings with growing rate (same with real models). Suspected core SAS/gimbal defect, not investigated.
- In the map view the flight keys do not steer; a scripted player uses the SAS mode commands there.
- Time-box scripted pilots: each build and run cycle costs 5-30 min with the shared heavy-run turn.

**Why:** most of WP-57a's time went into one circularisation burn.
**How to apply:** when a scripted flight fails on attitude, stop early, test up to that point and report it.
