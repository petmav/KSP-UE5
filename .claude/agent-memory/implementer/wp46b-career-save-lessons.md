---
name: wp46b-career-save-lessons
description: WP-46b career in flight: save-path audit points, stale-file test trick, requested_scene needs n_seen=0, KSP-dev data reads can be denied
metadata:
  type: project
---

- C ABI tests: reset n_seen = 0 before a command whose scene request is read with requested_scene().
- To gate "saved on the way out": put persistent.sfs back to its old content after an action, then take the path.
- A deny rule can block reading decompiled/KSP-dev/KSP_x64_Data: report it, do not work around it (extract_career.py was left unrun).
