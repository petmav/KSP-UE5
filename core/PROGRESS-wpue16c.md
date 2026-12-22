# WP-UE-16c: plumes of the older engines (branch wpue16c)

- done: legacy fx_* objects in core (one per line), AutoPlaceFXGroup, Part.Start begin order in the host, kspcore_fx_legacy rows,
  prefab data loader, ue5/Tools/extract_fx_particles.py + synthetic test, gates capi.fx_legacy(_reference), unit WP-UE-16c.
- next: build (-Ci), run the gates, STATUS section, merge origin/main, PR.
- gates green (capi.fx*, unit WP-UE-16*, twin hash unchanged); STATUS written; origin/main (#81, #82) merged.
- done: fresh suite 70/70; next: PR.
