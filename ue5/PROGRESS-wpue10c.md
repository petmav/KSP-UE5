# WP-UE-10, second half, shell side: progress

Task list: core/STATUS.md "WP-UE-10, second half, core side" -> "What the shell has to do".

- [x] Facade: `FKspSim::Nodes()` (`FKspNodeState`), converted as the part rig.
- [x] `KspShell/KspPartModel.{h,cpp}`: apply / restore / re-parent / release.
- [x] `UKspSimSubsystem`: instances per part actor, apply after placement, node time logged.
- [x] Tests `Tests/KspPartStateTests.cpp` (NodeFlight, NodeGimbalGear, NodeCost, NodeApply).
- [ ] Core build, editor build, test runs.
- [ ] STATUS / README / progress.csv, PR.
