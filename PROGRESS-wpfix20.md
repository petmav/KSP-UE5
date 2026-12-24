# WP-FIX-20: air for the jets, and every other hook that the hosted game never set

Branch `wpfix20`, worktree `D:/Projects/wt-wpfix20`, base int14 (`22827ddb`).

## 2026-12-24
- Cause of the jets without air: nothing set `ModuleResourceIntake::findModelTransform`. The same for RCS (`ModuleRCS::findModelTransforms`, `Hooks::rcsThrusters`) and for
  every engine outside the 19 of `core/data/engine_thrust_transforms.json`. `core/src/host/part_transforms.*` answers all of them from the part's model.
- Autosave on by default; the watched flights switch it off (`tests/capi/capi_autosave_off.h`).
- `core/tools/wpfix20/unset_hooks.py`: first list 21-30 s and with false "filled" (the same name in another class); now 5 s, types of the objects resolved. 1253 hooks.
  Run on wt-wp28c and wt-wpfix16 with this branch's list it names exactly the hooks this branch fills.
- Found with it, not known before: what a laboratory sends was lost and it never sent again; an orbital survey could not complete; the control points of a cockpit changed
  only their label; "Set as Target" on a docking port did nothing; an anomaly gave no technology. All filled (`core/src/host/scene_hooks.*`).
- The waits for a build slot were long (4 slots, 8 packages): the first build with all of this is still to come at 09:12.
