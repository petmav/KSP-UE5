---
name: effects-display-blend
description: How flames and smoke are blended in Unreal (WP-UE-16e) and what was measured; read before touching effects, materials or any claim about "too little smoke"
metadata:
  type: project
---

Particles are not translucent meshes: module `KspFxRender` draws them after the tone curve, on display values, with the game's own blend functions (`ue5/Shaders/KspFx.usf`).

**Why:** KSP blends display values (gamma space), Unreal linear light before a filmic curve. For flames (additive) that loses thin layers over bright ground. For smoke it was the other way round: the old path made it denser and whiter than KSP's. The game's own in-flight smoke is faint and grey; the visible smoke is a deliberate deviation (`ksp.SmokeDensity`, `ksp.SmokeLift`; 1 and 1 give the game's).

**How to apply:**
- The big cloud at the pad is a different KSP feature: `ModuleSurfaceFX.cs`, `SurfaceFX.cs`, `LaunchPadFX.cs`. Its prefabs need an extraction from the game copy. More density on the engine smoke does not replace it.
- To compare blending, use `Tests/KspFxReference.h` (CPU rasteriser, several blend models) on the picture without particles, with its depth. A model of Unreal's old path only matched once the filmic curve was in it; pure 2.2 gamma did not.
- The graphics card rounds every 8-bit layer: compare with an interval (each layer down .. each layer up), not one value.
- An sRGB typed render target has other dark values than the window: read the background from the same target.
- Core swaps old craft parts for their replacements (`PartLoader.cs:366-389`): look at the v2 part's config, not at the name in the craft file.
- New project modules must be in `Binaries/Win64/UnrealEditor.modules` when only modules are built; `build.ps1` adds them.
- Related: [[frame-timing]]
