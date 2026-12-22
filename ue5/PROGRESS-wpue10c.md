# WP-UE-10, second half, shell side: progress

Task list: core/STATUS.md "WP-UE-10, second half, core side" -> "What the shell has to do".

- [x] Facade: `FKspSim::Nodes()` (`FKspNodeState`), converted as the part rig.
- [x] `KspShell/KspPartModel.{h,cpp}`: apply / restore / re-parent / release.
- [x] `UKspSimSubsystem`: instances per part actor, apply after placement, node time logged.
- [x] Tests `Tests/KspPartStateTests.cpp` (NodeFlight, NodeGimbalGear, NodeCost, NodeApply).
- [x] Core build, editor and Game build, test runs (19 tests; StockSweep needs the game copy).
- [x] Fix found by the Kerbal X flight: quaternions next to the rotator pole.
- [x] STATUS / README / progress.csv.
- [ ] PR.
- [ ] Main checkout, after merge: StockSweep and the in-game look (STATUS "Part rendering, second half").
