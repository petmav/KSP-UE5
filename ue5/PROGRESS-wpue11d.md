# WP-UE-11d progress (terrain scatter)

- [x] Core: `kspcore_scatter`, settings, tests (`WP-UE-11d*`, `capi.scatter`), parity hash unchanged
- [x] Extraction: `Tools/extract_scatter.py`, run for all 13 bodies
- [x] Unreal: `UKspScatterView`, `M_KspScatter` / `M_KspScatterCutout`, cvar `ksp.Scatter`, `KspUe5.Scatter.Views`
- [x] Pictures from 2, 30 and 300 m looked at; cost of a picture measured (not the frame time of a `-game` flight)
- [x] Whole Unreal suite after the merges (#90 to #98): 47 tests, 47 pass; its highest memory 30.3 -> 17.3 GB
- [x] Fresh core build and suite after the merges (79/79 with #99); both complete random orders before the merges; `pr_review.py` (0 failing checks)
