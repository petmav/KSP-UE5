# WP-UE-12 progress: scaled space, sky, sun, skybox

Branch `wpue12`, worktree `.worktrees/wpue12`.

## Done

- `Source/KspShell/KspSky{Maths,Assets,View}`: scaled bodies, GalaxyCube, Sun surface and coronas, sunlight, SkyAtmosphere.
- `Source/KspUe5Editor/KspCreateSkyMaterials`: six sky master materials, called from the KspCreateMaterials commandlet.
- `Source/KspUe5/Tests/KspSkyTests.cpp`: `KspUe5.Sky.{Build,Missing,MunDisc,FadeCrossover}`; `Scripts/test.ps1 -Render`.
- Small edits: `KspSim` facade (PlanetariumRotation), `KspSimSubsystem` (sky replaces the stand-in sun light and map body markers).
- core built in this worktree.

## Review round (merge of origin/main 0ae2eca6)

- Pad ground colour fixed (two sun lights); `KspUe5.Sky.GroundColor` added.
- Map view: core gap, `KspUe5.Sky.MapView` skips until WP-UE-02's MapView port is in.
- Screenshots pad, 70 km, orbit committed. Suite rerun, game target built, frame time remeasured.

## Left

Map view and its screenshot (after WP-UE-02); sunlight / flare data; first-frame load hitch; scaled planet against the terrain at 110 km.
