---
name: unreal-packed-rotation
description: Unreal keeps a primitive's rotation in 16 bit numbers, so big meshes side by side gap by centimetres; how to recognise it and what to use instead
metadata:
  type: project
---

Unreal's GPU scene packs the rotation of every primitive (`FCompressedTransform`, RenderTransform.h), up to 0.00005 rad off; the place is exact.
Each mesh is then turned a little about its OWN origin: two 7 km terrain quads with the same rotation stood 15 to 33 cm apart at their
common edge, and the sky shone through as a one-pixel line (WP-UE-64, 2026-12-31). `FKspRenderAnchor::SurfaceFrame` turns the whole body to a
rotation that packs without loss, about the camera.

**Why:** the first guess (float32 rounding of KSP's vertices, 0.8 cm there) was believed for hours; the size of the gap ruled it out.
**How to apply:**
- Turn a gap in pixels into metres first (angle x distance, also along the ground) and compare it with the suspected cause. Error that grows with
  the size of the mesh = rotation; error that is the same everywhere = position.
- Any big mesh made of tiles (ground, sea, rings, far buildings) needs one lossless rotation for all tiles. The pivot is the camera or craft, not
  the render anchor: that may be 100 km away, and the ground would shift by metres under a landed ship.
- A test can ask the same class what the card will use: `FCompressedTransform(FRenderTransform(M)).ToRenderTransform()`.
- `core/tests/test_pqs_ocean.cpp` (cracks) shows that KSP itself leaves open edges between quads, but only over 300 km away.

Also from that package: core's quad streams are delivered once, the biggest part with `kspcore_scene_loaded`, before the scene's screen is up.
Whoever adds a scene that shows ground takes them in `UKspSimSubsystem::Place` every frame. See [[scatter-wpue11d]], [[unreal-builds]].
