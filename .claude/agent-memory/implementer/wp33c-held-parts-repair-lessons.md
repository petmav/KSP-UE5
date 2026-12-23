---
name: wp33c-held-parts-repair-lessons
description: WP-33c facts for hosted inventory, placement and repair tests (empty mirror models, sandbox repair rules, reach of repair buttons)
metadata:
  type: project
---

- The GameData mirror's `.mu` files are empty: a hosted part has no colliders and no named transforms unless a stand-in is listed in `reduced_model_dir`. A lamp never overlaps and a parachute's Repack throws; `core/tools/wp33c/check_full.py` writes box stand-ins into its work folder.
- A sandbox game asks no trait for repairs; set `EnableKerbalExperience = True` in the quicksave to test the engineer checks.
- Kerbal X's kerbal hangs out of the 4 m reach of chute and legs; the test moves the parts in the quicksave.
- Engineer-level messages carry a level placeholder: match them up to it, not as whole strings.
