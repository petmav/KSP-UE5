---
name: processing-modules-in-flight
description: WP-28c - how the resource / heat modules run in the hosted flight, what moves in older tests when a dormant module starts to run, KSP rules a reference misses
metadata:
  type: project
---

A new or changed part module: run `core/tools/wp28c/module_ticks.py` (ctest `tools.wp28c_module_ticks`). It fails when a stock module's per-frame method has no caller in the
hosted flight and no listed reason. A module ported and unit-gated is not proof that a flight runs it.

**Why:** the audit of 2026-12-24 found generators, converters, drills, ablators, radiators and the lab all ported, all tested, none called.

**How to apply:** once dormant modules run, older tests that encoded their silence fail, and the C# says who is right: the infinite-electricity cheat frees requests only
(Part.cs:6486), alternators keep charging; engines carry a hidden 0.12-unit charge buffer (`isVisible = False`) that saves hold and the part window leaves out.
Rules a Python reference of the converters easily misses: electric charge requests are divided above 100x warp (ResourceBroker.cs:29), a FillAmount counts per part
(PartSet.cs:192), a sandbox crew has level 5 (ProtoCrewMember.cs:1293), Mono rounds a float to 7 digits before the format's own rounding, a part over its temperature
limit explodes by chance (Part.cs:4218).
An engine part that is not in `core/data/engine_thrust_transforms.json` shows its thrust and pushes nothing (29 of 48 stock engines on 2026-12-24): check the list before
choosing an engine for a test flight. 
A passing `capi.kerbalx_orbit` says nothing about its state hash: no gate compares it. Read `STATE_HASH` in `LastTest.log` (or `capi_kerbalx_orbit_work/final.hash`) after
every merge of a behaviour change. To find what moved it: write the hash per frame, then hold single module classes back (set the cached `FlightRole` to None).
Related: [[flight-fixture-lifecycle]], [[host-seams-unset]].
