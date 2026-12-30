---
name: wpue50-settings-screens-lessons
description: WP-UE-50 (settings screens in Unreal) traps - SButton padding hides short labels, Revert resets key rows, shared GameSettings quality cvars
metadata:
  type: project
---

- An SButton in a narrow SBox shows nothing for a short label ("<", "[x]"): set ContentPadding(0,1) and give about 40 px. Only the rendered picture shows it; SimulateClick tests pass regardless.
- KSP's Revert puts back every row including key bindings: in scripted tests revert before rebinding.
- GameSettings default TEXTURE_QUALITY is 1 ("Half Res"), so applying settings at start sets a mip bias.

**Why:** found by the first picture pass and first test run.
**How to apply:** any new Slate screen test; look at the pictures before believing a pass. See [[wpue14b-flight-screen-lessons]].
