---
name: wp48a-lights-lessons
description: hosted-flight test facts from the lights package (synthetic models, key release, part ids, wheel rigs, older tests that list ported classes)
metadata:
  type: project
---

- `ProcessRigFile` prefers `data/wheel_models` over the reduced model dir, so a synthetic gear needs a patched copy of `core/data` (hard links) as data_dir. The reduced gear rigs have no lights or renderers.
- `capi_followups_common.h` `frame_keys` never sends `keys_up`: a held key such as brakes stays held; send your own release frame.
- `probe_part` only finds parts of the active vessel; cache the id to follow a decoupled part.
- Editing `temp` in a save does not explode a part; drop the craft with `/setposition` through `kspcore_console_execute`.
- Porting a module class breaks older tests that list unported classes or cfg resources: `test_modules.cpp`, `test_resource_modules.cpp`, `tools/wp28c/module_ticks.py`, `tools/wpfix20/unset_hooks_allowed.txt`.
- `WP-PERF-1` in `test_modules.cpp` fails in a filtered run without the fineprint tests (SentinelModule registration).
