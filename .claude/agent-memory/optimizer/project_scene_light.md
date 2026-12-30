---
name: scene-light-and-test-pictures
description: Unreal pictures from tests were encoded twice, how the game's gamma-space light is built into the materials, how to read a formula out of a compiled KSP shader
metadata:
  type: project
---

WP-UE-11f (2026-12-30) finished the scene light after WP-UE-11e had left it failing for a week.

- A render target made in code with an `*_SRGB` format keeps display gamma 1: the tone mapper then raises to 2.2 and the card encodes again.
  Use `RTF_RGBA8` and `TargetGamma = 2.2`. Pictures saved by tests before that date are too dark in the shadows; do not judge from them.
- `ULightComponent::SetLightColor(Color, false)` stores linear bytes, which the engine reads as sRGB: some red goes missing.
- Unreal's sun must not make the game's sum. The material works out the shadowed and the lit value, the engine only picks between them.
  A highlight brighter than base colour 1 allows: turn the normal towards the sun.
- Everything unlit with a brightness of its own (glow of the air, lamps, tests with a fixed 10 lux) has to follow the light's unit.
- `ue5/Tools/print_shader.py` shows which Unity lighting formula a KSP shader was compiled with.

**Why:** the failing test had several causes at once, so each fix alone looked useless.
**How to apply:** compare scene colour and display value separately, per surface and light, before changing a material. See [[effects-display-blend]], [[project_unreal_builds]].
