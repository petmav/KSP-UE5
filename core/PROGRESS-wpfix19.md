# WP-FIX-19: the collider gaps WP-FIX-17 left open

Branch `wpfix19` on int14 (e5fb4d9e). Newest at the bottom.

- Item 1 (variants): written. `ksp/host/model_rules.hpp` (flags, lamps, the names of the switched objects), `MovingColliders` watches parts whose objects
  are switched, the editor's part colliders come from the live model. Item 3: the two lamps that can be aimed turn.
- Found on the way: `VesselPhysics::Rebuild` inside the physics step lost the tick's forces (gravity, drag, thrust). Fixed, with a test.
- Item 2 (fairings): `ksp/host/fairing_colliders.hpp`. Walls while it is closed, bodies after the deploy, contacts of parts with bodies of no vessel.
- Item 4: `capi.contact_cases` (claw, ports with a shield), a panel that breaks when it hits something, a save while a bay is closing. The claw's ray was never
  answered in the hosted game, and nothing told a panel of a hit: both fixed.
- Item 5 (the rover on the ramp): cause found, KSP's own wheel law (`Wheel.cs:78-82`: the least inertia of a wheel, times 8 substeps, is more than a light rover
  weighs), not the slide on Tylo. `tools/wpfix19/slope_creep_reference.py` gives the same numbers from the C# alone. Nothing changed.
- Claws and ports, second look: the claw's ray starts a little behind the node (Jolt rests 2 cm deep, PhysX does not), an arm that comes up under an anchored load breaks the
  anchor, the torque of two ports lets go of it, and the exception of a part's button no longer eats the other commands of the frame. Each has a test that fails without it.
- With the real models (`tools/wpfix19/contacts_by_hand.c`): both claws and the shielded port are right in all six cases, the six stock crafts with a fairing stay whole.
- Found, not changed: this host unpacks a launched craft at once, KSP after half a second. Two ports of one craft within 0.5 m of each other at the launch meet here, closed shield or
  not. It would move every launch and both state hashes.
- `main` (386b590f, #141) is merged.
