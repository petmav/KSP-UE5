# WP-UE-02 (crew mass in flight): Part.FixedUpdate, the Kerbal X on the pad

Branch `wpue02c` (from `wpue11c` b80f038f). Worktree `.worktrees/wpue11c`.

## Facts found
- Script order (run1-L_calltrace.csv seq 22-276 vs 278): Part.FixedUpdate runs before the part's own modules, all of them before
  FlightIntegrator. So the crew mass of a tick is in UpdateMassStats of the same tick.
- ACTIVE parts: ModulesOnFixedUpdate recomputes `mass`, it does not clear `inventoryMass`, so `inventoryMass += num2` grows every tick
  (only the debug screen reads it). Not ACTIVE: UpdateMass clears it.
- No stock module overrides PartModule.OnFixedUpdate except ModuleComet. Some C++ modules map Unity's FixedUpdate to OnFixedUpdate, so the
  port must not call them a second time.
- kerbal = 0.045 (Physics.cfg) + 0.004 evaChute + 0.02 evaJetpack + 5 x 0.005 EVA Propellant = 0.094 t. The host never installed
  KerbalInventory, so InventoryMass / ResourceMass were 0.
- Initial throttle is 0, not half: PRELAUNCH_DEFAULT_THROTTLE = 0 (GameSettings.cs:1226), measured 0.000 in the host.
- Kerbal X stands on 3 launch clamps. Host gaps: ShipConstruction::env.onPutToGround never set (craft 3.14 m too low), LaunchClamp SetJoint
  hook never set, tower / anchor not in the colliders.

## State
- [ ] Part::FixedUpdate + slot in PartModuleForces + KerbalInventory in the host
- [ ] reference script + gate, capi_host against the capture
- [ ] clamps: put to ground, world joint, anchor collider; half-throttle analysis
- [ ] STATUS, progress.csv, fresh suite, random orders, WSL syntax, pr_review, PR
