---
name: wpue66-cockpit-view-lessons
description: Unreal traps of the cockpit view (FPreviewScene, scene captures shown in Slate, first-use material, kerbal head node)
metadata:
  type: project
---

WP-UE-66 (cockpit view and portraits, 2026-12-31):

- `FPreviewScene::AddComponent` applies its transform only to components that are not attached: set the relative transform before adding a child, or every child sits at its parent's origin.
- `SCS_SceneColorHDR` alpha is the inverse opacity and `SCS_SceneColorHDRNoAlpha` leaves alpha useless: a capture drawn with a plain Slate image brush is invisible. Show captures through `M_KspInterior` (opacity = 1 - A).
- The first picture that uses a new UI material can lack it (shader still compiling); it looks like a missing overlay, not a bug.
- A kerbal prefab's `headTransform` is only the switch node of the head meshes and does not move; the head joint is `bn_headPivot_a01`.
- The `.mu` camera's near plane matters for portraits (without it seat parts clutter the foreground).
- A picture from a second camera placed behind the eye was the quickest way to find a misplaced interior.
