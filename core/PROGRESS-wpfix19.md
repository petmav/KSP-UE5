# WP-FIX-19: the collider gaps WP-FIX-17 left open

Branch `wpfix19` on int14 (e5fb4d9e). Newest at the bottom.

- Item 1 (variants): written. `ksp/host/model_rules.hpp` (flags, lamps, the names of the switched objects), `MovingColliders` watches parts whose objects
  are switched, the editor's part colliders come from the live model. Item 3: the two lamps that can be aimed turn. Tests to do.
- Found on the way: `VesselPhysics::Rebuild` inside the physics step lost the tick's forces (gravity, drag, thrust). Fixed, test to do.
