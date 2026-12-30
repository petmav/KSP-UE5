# WP-FIX-25: joints that change in flight, and the anchor of a landed ship

Branch `wpfix25` on `main` (b0c684ea). Newest at the bottom. OPEN-WORK rows 23, 46, 47, 48.

- Baseline: the complete suite on the untouched behaviour. `transfer` crashed once ("WP-07b transfer: Kerbin to Eve", access violation) and passed in 12 repeats; nothing of this package
  was in that program. See the open points in STATUS.
- Row 47: `PartAddTorque` lets go of the anchor (Part.cs:8686).
- Rows 23 and 46: `physics/active_joint` (ActiveJoint.cs, ActiveJointPivot.cs), a cone joint in `PhysicsWorld`, free pivots and same-ship joints in `VesselPhysics`, the hooks in the host.
- `capi.free_joints` showed two things nobody had written down: two ships that joined kept the distance at which they were caught (claw up to 10 cm, port up to 6 cm and 3.6 degrees) until the
  next time warp or load; and undocking one of two pairs of ports after a load crashed (a null reference that KSP has too). Both fixed.
- Row 48: not moved. What a player can see of it (ports and claws of one craft that meet in the first half second) is closed on its own; no state hash moves.
- The first complete suite with the changes: no hash moved, two failures. `transfer` crashed again (11 of 60 runs side by side): the flight plan's last patch pointed to a freed one, a fault of
  WP-07b's time that a player could meet; fixed in `PatchedConicSolver`. `capi.moon_flight_descent_reference`: the lander drifted 1.9 cm, limit 1 cm: it was still swinging out on its legs 10 s after the
  touchdown, because its stability control now frees it from the anchor. The test waits 20 s; the limit is the old one; the drift is 0.4 mm.
- After the reset of the PC (16:47) nothing was damaged. From then on no complete suite here (rule of the user): only the tests this package can touch, the rest is CI's.
- PR #157, first CI run: Windows complete and green; three failures on Linux, traced there. (1) The lander again, after the load: it needs the same 20 s to settle. (2) "Stands still" of the ship with
  wheels: the ship was anchored and its rotation the same to the last digit, the test's `acos` gave 0.007 degrees for an axis and itself; now `atan2`. (3) The cone joint's test asked the whole spin to be
  zero; what is left is the slide round the level rim; it now asks for the lean and the twist. No limit was changed.
- 367d01d6: CI complete and green on both Linux builds and Windows. `main` 461a44c7 (#151, #156) merged: only the two documents conflicted. 27 of 27 tests the merge can touch pass, the hashes are main's.
