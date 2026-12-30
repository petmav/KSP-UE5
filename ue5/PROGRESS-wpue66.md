# WP-UE-66: cockpit view (IVA) and crew portraits

## Findings
- core capi.interior runs on the vanilla models in 8 s (1 space, 59 props, 52 meshes, 3 seats).
- IVA kerbal prefabs kerbalMale / kerbalFemale / slimSuitIVA* (sharedassets0): eye transform, kerbalCam, Mecanim controller
  KerbalIVAExpression (muscle clips, blend trees). InternalCamera serialized (level7): zoom 1.5 / 1 / 0.125, pitch -80..45, rot 80, fov 60.
- Interior meshes: DepthMask (depth only), KSP/InternalSpace (light map on uv2), MODEL texture swaps.

## Design
- Interior in a scene of its own (FPreviewScene), captured with alpha and composited over the flight picture (KSP's overlay),
  so no ship hull intersects it and DepthMask keeps its meaning. Portraits: cameras in the same scene, one capture a frame.

## Steps
1. [x] core: interior ABI additions + tests
2. [x] extract_iva_kerbals.py
3. [x] shell: interior view, clicks, HUD
4. [ ] portraits
5. [ ] automation tests and pictures

Pictures (Saved/Interior) good for Mk1 pod and Mk1 cockpit; open: portraits on the panel, Mk1-3 front view, lever test.
Trap: FPreviewScene::AddComponent ignores the transform of attached components (set the relative one first).
