---
name: wpue10d-part-shading-lessons
description: Rendered shader-vs-formula tests in Unreal - sphere mesh, shadows, leftover custom primitive data, memory-pressure test failures
metadata:
  type: project
---

WP-UE-10d (part shading, PR 107).

- Pixel tests against an analytic sphere: use /Engine/EditorMeshes/EditorSphere (the BasicShapes sphere's facets move N.V near the silhouette), sun shadows off for the formula cases (self-shadow softens the terminator by ~5/255), and skip N.V < 0.2.
- Custom primitive data stays on a component between cases; reset it, or a later "shadow" check reads an earlier case's emission.
- A lit UE material can reproduce a gamma-space shader with shadows: shadowed value to Emissive, BaseColor solved so Lambert x sun adds the difference.
- The create_materials commandlet rewrites every material asset; `git checkout` the ones you did not mean to change.
- `bad allocation` / a one-off SIGSEGV in ctest while Unreal runs beside it is memory pressure; rerun (see core/STATUS.md).
- "Before" pictures: commit, `git checkout origin/main -- ue5/`, move new test files aside, build, fly, `git checkout HEAD -- ue5/`.
