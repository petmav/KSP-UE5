# PROGRESS WP-UE-03 (camera controllers in core), branch `wpue03` from main `54fab965`

## Step 1 (done): the port and its gate
- `include/ksp/cameras/camera_natives.hpp`, `src/cameras/camera_natives.cpp`: native Quaternion.Lerp, RotateVectorByQuat, NormalizeSafe,
  AxisAngleToQuaternion, and the transform model (`CameraTransform`: parent, localPosition, localRotation, SetParent, SetRotation,
  Rotate / RotateAround). UNVERIFIED against Unity (no capture).
- `include/ksp/cameras/flight_camera.hpp`, `src/cameras/flight_camera.cpp`: FlightCamera (all five modes, targets, FoV, terrain pitch,
  wobble), CameraMouseLook, CameraManager (flight: CAMERA_MODE / CAMERA_NEXT, SetCameraFlight / SetCameraMap).
- `include/ksp/cameras/planetarium_camera.hpp`, `src/cameras/planetarium_camera.cpp`: PlanetariumCamera, a minimal MapObject.
- `tools/wpue03/camera_reference.py` (independent Python) -> `tests/data/wpue03_reference.json`; `tests/test_cameras.cpp`.
- Gate: 100 flight sessions (20 per mode) + 20 map sessions, 10,920 frames, 0 mismatches (FNV digest of every frame's state).
- Mutation checks (each restored): terrain localPitch clamp, chase 0.7 / 0.9 thresholds, terrainPitch max, ORBITAL radar switch,
  wobble, middle double click, map SmoothDamp dt: every one fails the gate.

## Step 2 (done): host wiring, snapshot, C ABI (`kspcore_camera.h`), capi test
- Cameras composed by the flight scene in `game_host.cpp`; snapshot camera block (`valid` 1, mode, pose, FoV, map pose);
  `kspcore_camera.h` (commands 32-39, `kspcore_camera_get`, `kspcore_camera_map_targets`); `capi.camera` (pure C).

## Step 3 (done): docs, progress.csv, full verification
- GCC: `updateFoR(GetChaseFoR(v), FoRlerp)` argument order (C# left to right) fixed; GCC 13 gate passes.
- `-rs=11` shuffle: WP-12c loader failed. ddmin over the shuffled order: WP-UE-02 sim destroy, WP-12c materials, WP-38d
  ContractSystem.ConstructShip, WP-12c loader. GCC ASan: heap use after free of `ShipConstruction::env.CurrentGame` (host flight start,
  older than this package). Fixed in the host. Also the WP-50 GameSettings cases no longer write `settings.cfg` into testdata/ (`InputFixture` scratch path).
- Fresh suite: 100% tests passed, 0 tests failed out of 61 (configure 1s, build 43s, test 224s).
- Whole binary `--order-by=rand -rs=11` and `-rs=27`: 1171 / 1171 cases, 1,718,205 assertions passed each.

