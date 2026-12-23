---
name: wp34a-interior-lessons
description: Hand-built test worlds and Python golden references for flight-scene ports (WP-34a cockpit interiors)
metadata:
  type: project
---

Traps met in WP-34a, each cost a build turn:

- A hand-made `Part` has `fields.orgRot` = (0,0,0,0); set identity.
- `vessel.orbitDriver` is a `unique_ptr<OrbitDriver>`; `StageManager::CanSeparate` throws without an Instance; input-driven code in golden_runner needs `GameSettings::SetDefaultValues()` (else access violation).
- Python references of game data must skip `zDeprecated`, `PluginData` (UrlDir.cs:627); axis input is clamped to 1 (AxisBinding_Single).
- Write C# line cites only after grepping the line; `check_cites.py --fix` repairs `File.cs:N` comments, pr_review shows them a few at a time.

**How to apply:** when writing a new dataset world or cite comments. See [[gotchas-core-port]].
