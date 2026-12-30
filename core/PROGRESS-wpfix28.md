# WP-FIX-28 progress (a light upper stage swings under SAS and thrust)

- [x] read: VesselAutopilot / VesselSAS / PIDclamp / ModuleGimbal / ModuleReactionWheel against the C#: the same line by line
- Suspect: `liquidEngine3.v2` in the stock `B_goForOrbit.sfs` has `rotation = 0,-0.91249942,0,0.7071069`, |q|^2 = 1.3327 (the only such part in the
  stock trainings). Unity's Transform.rotation setter makes a unit quaternion of it; core keeps it as it is in partTransform.rotation and in the physics.
- [ ] measure: tests/capi/capi_sas_hold.c + sas_probe.cpp, cases from tools/wpfix28/stage_save.py (stock rotation, the same with unit length)
