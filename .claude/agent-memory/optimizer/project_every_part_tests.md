---
name: every-part-tests
description: WP-FIX-21 - how to test every stock part of a kind in a hosted flight with an independent judge; counting stock parts; traps of small test ships and of the judge
metadata:
  type: project
---

One small ship per stock part, the forces dumped per tick, and a Python judge that recomputes them from the cfg found four faults that crafts and unit gates had not shown (engines
without a table entry, an engine without its own body, two-mode key bindings that counted always, an intake that lost its resource id).

**Why:** test crafts carry the same few parts, so a fault of one part type stays unseen; and commands sent by the real keys show faults that commands set in the state do not.

**How to apply:**
- Count parts as KSP does: folders `zDeprecated`, `PluginData`, `.svn` are not entered (UrlDir.cs:627), and `harness/captures/out2/part_database.json` holds the game's own list. My
  first count (48 engines) had 9 dead parts in it.
- A new game per ship (ships left on the pad collide with the next), 100 frames before staging, a low ship (a tall one falls over and loses the engine).
- Module forces sit in `part.forces` only between the modules' FixedUpdate and FlightIntegrator.Integrate: wrap `FlightScene::hooks.beforeFlightIntegrator`, do not read them after a frame.
- A judge that prints only its first 40 findings hides the rest: group all of them by part and rule before deciding what is wrong.
- `Transform.position` / `rotation` round per operation to float32 (`UnityNative`), `Vector3` code in C# does not (`MonoFloat`): last-bit differences between a table and a model came
  from mixing the two.
- Fly the test with the OLD data too before calling it proof: ComSat Lx "with an LV-T45" lifted off before the fix as well, because it carries the hidden old part `liquidEngine2`; the
  part that the editor offers is `liquidEngine2.v2`.
- When a fix makes another gate red, read the C# before touching the fix: `capi.inventory` pressed A where KSP wants J, so the gate had encoded the fault.
- Seams are not only `std::function`: a plain `static inline bool present` is missed by `tools/wpfix20/unset_hooks.py`.
Related: [[host-seams-unset]], [[flight-fixture-lifecycle]], [[processing-modules-in-flight]].
