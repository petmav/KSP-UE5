# WP-UE-65: reentry flames, transonic vapour, engine ground effect (branch wpue65)

## Facts found (game files, clean install)
- level7 FXLogic: AerodynamicsFX (Condensation / ReentryHeat values), FXCamera (path 65), directional light reentryGlowLight (cull mask parts), AudioSource airspeedNoise = clip reentry_burn (loop).
- FXCamera: replacement shader KSP/FX/ReentryFlames (20/10/5 passes = k/N copies, k=1..N-1), additive SrcAlpha One, ztest, no zwrite; culls layers Default + EVA; FXMainTex = 'standard' 512x512 (sharedassets7 232).
- Vertex: disp = t*len*(obliq*t^falloff2*flow + (1-obliq)*normal); alpha f = (1-sat(-flow.n)^falloff3)*(1-sat(flow.n))*(2-t^2-edgeFade)*(1-occluded); colour *= f^falloff1; out a = f*intensity*(LOD+1)*f^falloff1.
- Surface FX: SurfaceFX / WaterFX prefabs (sharedassets0), PadFXReceiver (sharedassets9, trigger boxes, tag LaunchpadFX, layer 30).

## Steps
- [ ] core: prefab values, aero + surface state, host, ABI, python reference gate
- [ ] ue: flames/vapour, surface particles, sound, tests, pictures

## State at the end

Core port and gate, ABI, bridge, material, view, particle hook, sound and the AirFx tests done. See the STATUS sections.
