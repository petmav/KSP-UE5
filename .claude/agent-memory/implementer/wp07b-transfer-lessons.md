---
name: wp07b-transfer-lessons
description: Maneuver tool / transfer planner port: how to gate a worker-thread calculation, traps in the reference, KSP behaviour found
metadata:
  type: project
---

WP-07b (2026-12-24) ported TransferMath / TransferTypeSimple. Gate: a stdlib Python second implementation fed by a JSON dump the doctest writes (ctest FIXTURES_SETUP).

- Unit tests that place bodies must call `CBUpdate()`, or body frames are zero and longitude-based numbers agree by accident. The reference then needs `Planetarium::Zup` too (orbit positions are turned by it).
- A target's numbers at ut 0 for the home world's moons are rounding residue (body at the world origin): exclude and say so.
- KSP behaviour, not port bugs: no encounter for Minmus/Dres/Eeloo from an equatorial orbit; the correction burn practically never fires (InterceptBody walks 10 patches onto an empty one); Mun->Kerbin aims inside Kerbin.

**How to apply:** when a result looks wrong, print the patch chain before suspecting the port; a temporary DBG build costs a full load-turn wait (20 min), so print everything at once.
