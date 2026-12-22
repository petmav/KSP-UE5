# WP-UE-11 second half, core part (branch wpue11b)

- [x] Survey: colour writers in the stock stacks (PQSLandControl createColors is false on Mun, Minmus, Ike, Vall, Bop, Tylo,
      Gilly, Pol: the earlier "Minmus is complete" claim was wrong).
- [x] Ported: the four colour mods (pqs_mods_color), colour statements of VoronoiCraters, VertexPlanet, MapDecal(+Tangent),
      MapSO.GetPixelColor, Gradient.Evaluate (native, unverified), per-vertex build state for the parallel height pass,
      generator (gen_wp11_terrain.py) + regenerated pqs_prefab_data.cpp.
- [x] tools/wpue11b/colour_reference.py -> tests/data/wpue11b_reference.json; tests/test_pqs_colors.cpp.
- [x] Build + gate run: 0 ULP (15 bodies, 3600 vertices, 9840 colours); mutations caught
- [x] wp12 reference regenerated (only Mun build colours changed; heights identical)
- [x] extract_terrain.py extracts colour maps (not run: the game copy is denied to the session)
- [x] STATUS, README, progress.csv
- [x] full verification (61/61, rs 11 and 27, WSL syntax, pr_review)
- [ ] PR
