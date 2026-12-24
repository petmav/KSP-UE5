---
name: wpue47-editor-halls-lessons
description: Editor hall extraction and drawing, test-picture double gamma, icon capture, UE signature slips (WP-UE-47)
metadata:
  type: project
---

- Editor scene is `level6` of the game copy (cameras, RenderSettings: ambient and fog). `level10`-`level17` are the additive scenery and interiors; their own RenderSettings are not in force. No light probes in the interiors.
- Pictures composed in an editor test by drawing a render target through Slate are gamma encoded twice (washed out, noisy darks). Use a plain `UTexture2D` as the backdrop; `_scene.png` is the true view.
- Part icons: capture base colour, normals and depth and shade on the CPU; independent of scene lights and exposure.
- **Why:** three "flaws" reported from pictures were partly this composite.
- **How to apply:** compare with `_scene.png` before judging brightness from a UI picture.
- After changing a signature in a header, grep the .cpp definition in the same edit; a UE compile turn costs about 20 minutes.
