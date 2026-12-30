# WP-FIX-28 progress (a light upper stage swings under SAS and thrust)

- [x] read: VesselAutopilot / VesselSAS / PIDclamp / ModuleGimbal / ModuleReactionWheel / ModuleRCS torque / MOI against the C#: the same line by line
- [x] measured (`tests/capi/capi_sas_hold.c` + `sas_probe.cpp`, cases from `tools/wpfix28/stage_save.py`): the saved engine rotation has |q|^2 = 1.3327; the
      same ship with that one rotation made a unit quaternion flies steadily. Stability assist only drifts (it locks on to a new attitude while the ship
      turns); a mode with a fixed direction loses the ship from throttle 0.2 on
- [x] fix: `UnityNative::TransformRotation` where a pose is made from a saved rotation; `orgRot` itself stays as read
- [x] with the fix switched off: the unit case, `capi.sas_hold` and `capi.tutorial_ascent` fail
- [x] "Go For Orbit" to its last page; state hashes `98776b45d794cd63` and `ed25afc287f3686e` unchanged
- [x] probe, satellite, Kerbal X, plane: identical with and without the fix; unit tests in random order, pr_review
- [ ] PR, CI
