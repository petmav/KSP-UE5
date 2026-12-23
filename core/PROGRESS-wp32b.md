# WP-32b progress: a kerbal leaves the ship in the hosted game

- [x] host side (`src/host/eva_host.cpp`), C ABI (`include/kspcore/kspcore_eva.h`), physics queries (`PhysicsWorld::RayCastAll`,
      `OverlapSphereShapes`, `ShapesOverlap`, `ShapeRayCast`; `VesselPhysics::SetPartPose`)
- [x] exploratory run on the pad: leave, climb down, let go, ragdoll and recover, walk, grab, climb up; `capi.flight_slice_twin`
      keeps STATE_HASH 2c4ae66445a41c81; EVA unit tests 109 / 109
- [x] gate `capi.eva`: pad (ladder, walk, turn, run, jump, EVA report, board, 23 m fall), water, crash, orbit (jetpack out and back)
- [x] expected values: `tools/wp32b/reference.py`
- [x] unit tests of the new physics calls and the data loader (`tests/test_eva_host.cpp`)
- [x] extraction tool for the prefab values, with its test (run on the game once, by the main session, before schema 2)
- [x] STATUS / README / progress.csv, checklist (93 tests: 92 passed, `capi.eva_real` skipped; both random orders; parity hash), PR
- [x] the hatch pick on real data: set-up (one folder for two purposes) and aim of the test; `tools/wp32b/eva_real.py` looks for the hatch
- [x] the extracted kerbals (local only) leave, climb, walk, run, jump, swim, fly and board, with a stand-in pod: `capi.eva_real`, skipped without them
- [x] a clip that starts late is a note; schema 2 of the extraction (raw wrap modes, layer matrix, ragdoll switching)
- [ ] the game's own pod: to be started by the user's session (STATUS "The real kerbals")
- [ ] rest: STATUS "WP-32b", "Rest list"
