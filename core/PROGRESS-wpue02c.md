# WP-UE-02 (crew mass in flight): Part.FixedUpdate, the Kerbal X on the pad

Branch `wpue02c` (from `wpue11c` b80f038f, `origin/main` 356c12fe merged). The write-up is in `core/STATUS.md`, "WP-UE-02, crew mass in flight".

## Facts found
- Script order (run1-L_calltrace.csv seq 22-276 vs 278): Part.FixedUpdate runs before the part's own modules, all of them before
  FlightIntegrator. So the crew mass of a tick is in UpdateMassStats of the same tick.
- ACTIVE parts: ModulesOnFixedUpdate recomputes `mass`, it does not clear `inventoryMass`, so `inventoryMass += num2` grows every tick
  (only the debug screen reads it). Not ACTIVE: UpdateMass clears it.
- No stock module overrides PartModule.OnFixedUpdate except ModuleComet. Some C++ modules map Unity's FixedUpdate to OnFixedUpdate, so the
  port must not call them a second time.
- kerbal = 0.045 (Physics.cfg) + 0.004 evaChute + 0.02 evaJetpack + 5 x 0.005 EVA Propellant = 0.094 t.
- Seat reduction (PartLoader.cs:1226): 0.094 t per seat for parts with ModuleCommand, 0.045 for other crewed parts. UrlDir.cs:627 skips
  every `zDeprecated` folder, so those parts are not loaded.
- A kerbal gets its default inventory only in the main menu, the editors and the mission builder (ModuleInventoryPart.cs:750).
- Initial throttle is 0, not half: PRELAUNCH_DEFAULT_THROTTLE = 0 (GameSettings.cs:1226).
- No RB anchor on a clamped vessel: VesselAnchorExceptions has LaunchClamp (Vessel.cs:1567).
- A joint break rebinds the vessels before the contact host ran: the impact of that step never reached the part (fixed, BindContacts).

## State
- [x] Part::FixedUpdate + slot in PartModuleForces + KerbalInventory in the host
- [x] reference script + gate, capi_host against the capture
- [x] clamps: put to ground, world joint, foot plate; half-throttle analysis and gate
- [x] STATUS, README, progress.csv
- [x] fresh suite 64 / 64, random orders 11 and 27, WSL syntax, pr_review; then the PR
