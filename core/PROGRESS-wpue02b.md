# WP-UE-02 (remaining): what the game host lacks for a flyable flight

Branch `wpue02b` (from `wpue10b` 92019224).

## State
- Written, not yet compiled: 1 staging tick, 2 UI hover (no lock), 3 NavBall prefab values, 4 flight VesselDeltaV, 5 PatchedConicSolver
  and patch view, 6 gauges / SAS view and command, 7 map toggle, ctest `capi.host`.
- Open: build and tests, HUD reference JSON, STATUS / README / progress.csv, ABI header docs, self-verification, PR.
- Blocked: altimeter unit labels and gauge prefab ranges (not in the extraction; decompiled/KSP-dev is not readable).
