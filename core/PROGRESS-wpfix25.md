# WP-FIX-25: joints that change in flight, and the anchor of a landed ship

Branch `wpfix25` on `main` (b0c684ea). Newest at the bottom. OPEN-WORK rows 23, 46, 47, 48.

- Baseline: the complete suite on the untouched behaviour. `transfer` crashed once ("WP-07b transfer: Kerbin to Eve", access violation) and passed in 12 repeats; nothing of this package
  was in that program. See the open points in STATUS.
- Row 47: `PartAddTorque` lets go of the anchor (Part.cs:8686).
- Rows 23 and 46: `physics/active_joint` (ActiveJoint.cs, ActiveJointPivot.cs), a cone joint in `PhysicsWorld`, free pivots and same-ship joints in `VesselPhysics`, the hooks in the host.
- `capi.free_joints` showed two things nobody had written down: two ships that joined kept the distance at which they were caught (claw up to 10 cm, port up to 6 cm and 3.6 degrees) until the
  next time warp or load; and undocking one of two pairs of ports after a load crashed (a null reference that KSP has too). Both fixed.
- Row 48: not moved. What a player can see of it (ports and claws of one craft that meet in the first half second) is closed on its own; no state hash moves.
