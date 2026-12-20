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

## Step 2: host wiring, snapshot, C ABI (`kspcore_camera.h`), capi test
## Step 3: docs (STATUS, README), progress.csv, full verification
