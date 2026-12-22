---
name: wpue11b-colour-lessons
description: PQS colour mods facts and traps - createColors false on 8 bodies, colour maps not extracted, height_oracle.json caching
metadata:
  type: project
---

- `PQSLandControl.createColors` is false on Mun, Minmus, Ike, Vall, Bop, Tylo, Gilly, Pol: check prefab flags before claiming a body is coloured.
- `tools/wp12/pqs_reference.py` only queries the oracle for missing entries: after changing anything the oracle computes, delete `height_oracle.json` first, then diff old vs new field by field.
- New cpp files must be added to the explicit list in `core/src/CMakeLists.txt`.
- Fresh Windows build at 4 threads about 15 min, ctest `-j 4` about 7 min, each full random-order unit run about 9 min.

**Why:** each cost a round. **How to apply:** terrain colour / wp12 reference work.
