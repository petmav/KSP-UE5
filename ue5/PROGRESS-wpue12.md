# WP-UE-12 progress: scaled space, sky, sun, skybox

Branch `wpue12`, worktree `.worktrees/wpue12`.

## Done

- `Source/KspShell/KspSky{Maths,Assets,View}`: scaled bodies, GalaxyCube, Sun surface and coronas, sunlight, SkyAtmosphere.
- `Source/KspUe5Editor/KspCreateSkyMaterials`: six sky master materials, called from the KspCreateMaterials commandlet.
- `Source/KspUe5/Tests/KspSkyTests.cpp`: `KspUe5.Sky.{Build,Missing,MunDisc,FadeCrossover}`; `Scripts/test.ps1 -Render`.
- Small edits: `KspSim` facade (PlanetariumRotation), `KspSimSubsystem` (sky replaces the stand-in sun light and map body markers).
- core built in this worktree.

## Measured

See `STATUS.md` "Sky": rendered tests pass, full suite 17 pass / 1 not runnable here, game target builds, pad frame time measured.

## Left

Screenshots (not made), sunlight / flare data, first-frame load hitch, look of the scaled planet against the terrain.
