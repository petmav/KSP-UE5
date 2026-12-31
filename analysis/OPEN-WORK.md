# What is still open (audit of 2026-12-24)

Base: branch `int13` (`463fbf5b`), which is main plus three finished packages. Nothing was built, run or tested for this audit: every "exists" or
"does not exist" below comes from reading `core/src`, `core/include`, `ue5/` and the STATUS files. "Not checked" means just that.

Sizes: **S** a few days of one agent or less, **M** one full package, **L** several packages. They are judgements, not measurements.

Needs: **none** = only the repository; **game** = the game's data on this PC (agents: only through this repository's scripts, from the unmodded install, read only; never by opening files under `decompiled/KSP-dev`); **capture** =
a recording from the running game; **Unreal** = a run in Unreal (was on hold from 2026-12-23 to 2026-12-30); **user** = a decision by the user.

The Unreal work that waited on `wpue11e`, `wpue14d`, `wpue16e`, `wpue41` (editor screens), `wpue46` (career screens, #128) and `wpue58` (debug window
and sound, #127) is combined on `uenext` (#135): it compiles, nothing of it has been run in Unreal. The plan for that run is `ue5/FIRST-RUN.md`.

Being worked on while this was written, so listed but not planned: WP-FIX-14 (saving), WP-FIX-16 (memory faults), WP-FIX-17 (colliders that follow
animations), WP-FIX-18 (ships that break at the spawn), WP-33c (building during a spacewalk).

## Open items, most missed first

| # | What a player is missing | Package | Where | Size | Needs | Depends on |
|---|---|---|---|---|---|---|
| 1 | Building your own rocket or plane: the VAB and SPH screens run in Unreal and their tests pass (2026-12-30); nobody has built a ship by hand yet. Action groups, resource amounts, variants and subassemblies: done (WP-UE-41b); missing there: action sets, axis options, the part window's mode switches. The halls are the game's (WP-UE-47, seen in pictures 2026-12-30): no crew, trucks, cranes or ship shadow. WP-UE-74: the part list takes a held part; the lesson and part windows stay off the controls. The screen keeps its own look | WP-UE-41 / WP-41 | `KspUi/KspEditorUi` | L | Unreal | editor core (WP-41a, 40d: done) |
| 2 | A career: space center, research, contracts, astronauts, recovering a ship. The screens run in Unreal and their tests pass (2026-12-30); nobody has looked at them or clicked through them yet | WP-UE-46 / WP-46 | `KspCareerShell`, `KspPanel` | L | Unreal; game (career values via `extract_career.py`) | WP-46a/b/c (done) |
| 3 | Any sound besides engines and stage clicks: music, ambience and menu sounds are written, their tests pass in Unreal (2026-12-30, without a sound device), but nobody has heard them yet | WP-UE-58 / WP-49 | `KspUi`, `kspcore_audio.h` | M | Unreal; game (audio extraction) | WP-49b (done) |
| 4 | done in WP-FIX-21: every engine and every RCS block pushes, from the part's own model, in tests from the tables; 20 of the 39 stock engine types were silent. Docking mode done in core (WP-FIX-24), its buttons and lamps in Unreal (WP-UE-14e), the pitch, yaw, roll and translation gauges in WP-UE-72 | WP-FIX-21 / WP-50 | `src/host/part_transforms.cpp`; `FlightUIModeController` | S | none for the key; Unreal | nothing |
| 5 | Ships that fall apart or behave wrongly at the start, and saves that lose things: done in core (WP-FIX-14, 17, 18). Left, from their STATUS sections: the autosave stays off by default; broken panel pieces and thrown-off shrouds vanish (row 26); ships of the refused rows of the spawn sweep use parts the install lacks | WP-FIX-14, 17, 18 | host | done | none | nothing |
| 6 | Kerbals outside: drawn since WP-UE-32, with hatch, crew list, keys and prompts; its tests pass in Unreal with pictures (2026-12-30). Left: a look by a person; the blending of several clips was never compared with the running game; faces do not move; the visor reflects no sky; the canopy does not sway; the things a kerbal holds (hammer, welding gun, golf club) are not drawn. Flags, samples, seat: row 44; portraits: row 15; crew transfer in the hatch window: done (WP-UE-14f) | WP-UE-32 | `KspShell/KspEva*`; `kerbalExpressionSystem.cs`; list in `ue5/STATUS.md` | M | Unreal; capture (blending); game (`eva/`) | nothing |
| 7 | Tracking station screen (our own design; core done). With #135 it is a list without the map | WP-44 | `kspcore_tracking.h` | M | Unreal | row 2 |
| 8 | Transferring fuel or crew between parts: done in core (WP-43b, `kspcore_part_transfer.h`) and in Unreal (WP-UE-14f: several part windows, In / Out / Stop, the choice of a part; tests pass 2026-12-30). Left: windows that show one resource of all parts | WP-43 / 33 | `KspPartWindowHost`, `KspEvaHost` | S | Unreal | nothing |
| 9 | The communication network in Unreal: done (WP-UE-61): ground stations, the signal display, the map lines and their modes, the lock of a probe without contact. Left: missions force the network off; no right click on the mode button (back a mode); signal bars have no tooltip; the tracking station draws the whole network only and was not looked at | WP-39, WP-UE-61 | `KspCommNet`, `KspFlightPanels`, `KspMapView` | S | Unreal | nothing |
| 10 | Settings menu and key rebinding: done (core WP-50b, Unreal WP-UE-50: both screens, rebinding, engine settings). Left: joystick axes and names are not reported; KSP's art; some engine settings have no Unreal counterpart (`ue5/STATUS.md`) | WP-46 / 50 | `KspInputDevice`, `KspUi` | S | Unreal | nothing |
| 11 | Inventory screens and placing ground parts: done in core (WP-33b) and in Unreal (WP-UE-63: the grid in the part window and the VAB / SPH, placing, retrieving). The part window opens beside its part and scrolls (WP-UE-69). Left: a look by a person; no throw-away in flight (it is the construction mode's drop) | WP-33 | `kspcore_inventory.h` | S | none | nothing |
| 12 | Picking parts off and bolting them on during a spacewalk: ported and hosted (WP-33d: mouse, pockets, gizmos, C ABI `kspcore_construction.h`). Left: the Unreal screen (ghost, gizmo, node markers, camera), weld sparks and sound loop, the physics hold of a dropped part; the Unreal panel so far shows reach, the mass limit and the containers (WP-UE-63) | WP-33d | STATUS.md "WP-33d" | M | none | nothing |
| 13 | Cockpit view from inside: drawn in Unreal (WP-UE-66) with the game's spaces, props and kerbals, keys, look, zoom, clickable controls, portraits. Left: the shader's light map, shadows inside, face expressions, instruments played by legacy animations, the camera switch by double click untried, comparison with a running KSP | WP-34 | `KspShell/KspInterior*`; list in `ue5/STATUS.md` | M | Unreal; game | nothing |
| 14 | Science result window, recovery summary and building screens in Unreal (core done; partly in #135) | WP-46 | `kspcore_career.h` | M | Unreal | row 2 |
| 15 | Ship, planet and crew information panels, crew portraits, temperature gauges, action group panel in flight, warp and date readouts: done in Unreal (WP-UE-43), and looked at over the 3D view with a real pointer (WP-UE-61). The kerbal in his seat is drawn into his portrait (WP-UE-66; no face expressions). The planet resource overlay: done (WP-UE-71) | WP-43 | `KspFlightPanels`, `KspPanelsHost` | S | Unreal | nothing |
| 16 | Planning a transfer to another planet with the maneuver tool: done in core (WP-07b) and in Unreal (WP-UE-63: the window in flight and map, the maneuver node, warp). Left: the orbit side pane's own layout; the alarm (alarm clock on hold) | WP-43 / 44 | `TransferTypeSimple`, `ManeuverTool` | S | none | nothing |
| 17 | Map extras: menus, site nodes, waypoints with navigation, contract orbits and the resource overlay are done (WP-UE-71). Left: `VesselLabels` (the flight view's floating labels), a rendered test with a contract orbit, "View in Tracking Station" from a flight | WP-44 | `MapContextMenuOptions/*`, `SiteNode`, `VesselLabels`, `ContractOrbitRenderer`, `OverlayGenerator` | S | Unreal | nothing |
| 18 | done in WP-UE-62: the editor draws the lamps, module colours and closed fairings (`KspUe5.Editor.Extras`) | WP-48 | `KspEditorTests.cpp` | S | Unreal | nothing |
| 19 | Reentry flames, vapour and ground dust are drawn (WP-UE-65). Left: none of it compared with the running game; no flames on kerbals; the dust on grass is hardly to be seen (the hold of a placed vessel that outlived its flight: fixed, WP-UE-72) | WP-48 | aero effects, `ModuleSurfaceFX` | S | Unreal; game | nothing |
| 20 | Right light of day and night (the game's ambient and sunlight): done and on by default (WP-UE-11f). Left: a look by a person; the brightness of the sky was never compared with the running game; two of ten checked ground points are up to 36 of 255 off | WP-UE-11f | `KspSceneLight`, `KspMaterialLight.h`; list in `ue5/STATUS.md` | S | Unreal; capture | nothing |
| 21 | Other worlds: only the KSC has buildings drawn (other launch sites are bare). Water on Eve and Laythe, ground textures of all bodies and the land around the space center scene are done (WP-UE-64) | WP-UE-13 | `extract_game_assets.py`, `KspSceneryView` | M | game; Unreal | nothing |
| 22 | Asteroids and comets are drawn in flight from core's mesh with the game's surface textures, and show on the map (WP-UE-61). Left: the asteroid shader is an approximation (no colour bands, saturation or specular), a comet's coma, tail and dust, comet fragments, a look at the tracking station list | WP-09 / 38, WP-UE-61 | `KspSpaceObjects`; fragments (`ModuleComet.OnFixedUpdate`) | M | Unreal | nothing |
| 23 | done: a ship docks to itself, holds and undocks, also after a load (WP-FIX-25); an unlocked port turns by its rotation axis (WP-FIX-27), seen on its model in flight (WP-UE-72). Left: never compared with the running game | WP-25 | `physics/vessel_physics_joints.cpp` | M | none | nothing |
| 24 | done in WP-28c: engine flames heat and push what they hit | WP-23 | `src/physics/exhaust_damage.cpp` | | | |
| 25 | The VAB / SPH and space center cameras are core's in Unreal (WP-UE-61). Left: a look at camera shake and wobble in a running flight | WP-47, WP-UE-61 | `KspSim::SceneCamera` | S | Unreal | nothing |
| 26 | done in WP-UE-62: part variants, thrown-off shrouds and broken panels, clip glows. Variant textures and numbers are on the fairing panels (WP-UE-72). Left: Silver keeps the default shader (the Mapped master draws metals black) | WP-UE-10 | `ue5/STATUS.md` (WP-UE-62) | S | Unreal | nothing |
| 27 | Own craft shadows on water, view from under water, KSC grass colour, clouds (not checked) | WP-UE-11 / 12 | terrain and ocean materials | M | Unreal | nothing |
| 28 | Flight autosave: done, on by default since WP-FIX-20 (WP-FIX-14 found the cause: KSP's own clean-up of landed debris at the space center) | WP-46c | `KSPCORE_CMD_FLIGHT_AUTOSAVE` | - | none | - |
| 29 | done in WP-FIX-27: missions generate new kerbals once the name tables are handed over (`kspcore_sc_set_prefab_data`, CREW_NAMES; a copy in `core/testdata/crew-names`), and craft start on the runway. The shell hands them over (WP-UE-72). Left: launch sites away from the space center; missions that start in an editor | WP-54 | `mission_host.cpp` | S | game (name lists) | nothing |
| 30 | Facility upgrade costs, reputation curves, new applicants' names and site names are missing unless a tool has been run on this PC and its output loaded | WP-36 / 46 | `ue5/Tools/extract_career.py` (run on this PC 2026-12-24, output in the gitignored `ue5/GameAssets/career/`; `capi.career_real` passes with it) | S | game | nothing |
| 31 | nothing to do for the stock game: none of the 533 cfg files of an unmodded `GameData` has a `PARTUPGRADE` or `UPGRADES` node (WP-FIX-27). `PartUpgradeManager` stays unported (mods only) | WP-06 / 35 | `PartUpgradeManager` not ported (stock use not checked) | S | none | nothing |
| 32 | Other languages than English and their fonts | WP-51 | `FontLoader`, `Language*`; dictionaries not in the mirror | M | game | nothing |
| 33 | Gamepad and joystick axes, typing through the game's input layer | WP-UE-08 | `KspInputDevice` | S | game (InputManager asset) | nothing |
| 34 | Main menu scene, loading pictures, the game's window style. WP-UE-67 did the gauge pointers and one window style; WP-UE-68 loads the game's menu scene, loading pictures with tips, dialog skin and pointer sprites. The atmosphere gauge is in (WP-UE-72). Left: the spinning planets between scenes, the menu kerbals' face expressions, loading screen fades | WP-UE-14 / 17 / 67 / 68 | `Tools/extract_menu_assets.py`; `KspShell/KspMenuScene`; `KspUi/KspStyle` | S | game; Unreal | nothing |
| 35 | Super-Heavy Lander tips over on the pad with the mirror's stand-in ladder; the fix is written and moves a parity hash | WP-FIX-13 | `core/tools/wpfix13/ladder_stowed_box.patch` | S | user | nothing |
| 36 | Proof that the parts look and behave right with the real models: stock sweep, real pod hatch, plumes and sounds by eye and ear, frame times with rendering, the playtest | WP-UE-10 / 16 / 18 | `ue5/STATUS.md` check lists | M | game; Unreal | rows 1-3 merged |
| 37 | Wheels, legs, servos, decoupling, warp limits and flight delta-v match the analytic law but were never compared with the game | WP-29, 52, 17, 10 | capture list in `core/STATUS.md` | M | capture | profiling build |
| 38 | Robotic arm scanner; robotics, surface science and mission content with real Breaking Ground and Making History data | WP-52 / 53 / 55 | `ModuleRobotArmScanner`; DLC not installed | M | game (DLC) | user owns a copy of the DLC |
| 39 | Mission editor screens | WP-56 | not started | L | Unreal | runtime (done) |
| 40 | Tutorials: the frame, the list and all fourteen stock lessons are ported (WP-57a to 57c); only the docking itself is not played by the tests. The shell shows the lists, flies the lessons (WP-UE-57) and plays the three construction lessons in the VAB (WP-UE-69). Left: Making History; a symmetry counterpart without a staging icon when the count is changed while the held part snaps; the game's own CoM / CoT / CoL marker meshes | WP-57 | `core/STATUS.md` WP-57c, `ue5/STATUS.md` WP-UE-57, WP-UE-69 | S | none | rows 1, 2 |
| 41 | Debug window in Unreal, object thrower, thermal and database editing screens | WP-58 | the window: #135, its tests pass in Unreal (2026-12-30), not yet looked at | S | Unreal | nothing |
| 42 | Alarm clock | WP-43a | branch `wp43a` | M | **user: not planned further** | |
| 43 | Editor leftovers | WP-40e | branch `wp40e` | S | **user: not planned further** | |
| 44 | Planting a flag, taking surface samples, sitting in the command seat | rest of WP-32c | `FlagSite`, `KerbalSeat` | M | **user: not planned further** | |
| 45 | done in WP-UE-62: fairing panels are drawn in the editor | WP-UE | `ue5/STATUS.md` (WP-UE-62) | S | none | nothing |
| 46 | done in WP-FIX-25: "Free Pivot" with its 30 degrees, "Lock Pivot", the grab inside the same ship. Left: a free pivot on an asteroid is not tested (that a claw holds one is, WP-09b) | WP-25 | `physics/active_joint.hpp` | S | none | nothing |
| 47 | done in WP-FIX-25: reaction wheels free a landed craft from its anchor at once | WP-20 | `PartAddTorque` in `physics/part_forces.cpp` | | | |
| 48 | A launched craft is under physics at once, in KSP after half a second. Left as it is (WP-FIX-25): it would move every state hash, and all a player would see is the ship settling on its clamps half a second later. The one case with a consequence, ports and claws of one craft that meet at the launch, now waits the half second by itself | WP-20 | `OrbitPhysicsManager.Start`, FlightGlobals.cs:796 | S | none; moves every state hash | not planned |
| 49 | done in WP-FIX-27: the chosen size sets mass and price, a large panel gets a body of its own. Left: nothing in core (the textures are the shell's) | WP-27 | `FlagDecalBackground` | S | none | nothing |
| 50 | To look at in a running KSP (from the code only): a load stays in the air when the door under it goes away; a loose payload in a closed fairing is pushed out; a light rover creeps on a steep ramp with its brakes on; ComSat Lx' fairing on the pad: caps at 1673 m/s, the lower halves turned back for one step (what to record: WP-FIX-26) | WP-FIX-19 | `core/STATUS.md` WP-FIX-19 | S | capture | profiling build |
| 51 | Rescue and recovery contracts cannot be met: accepting one spawns no stranded kerbal or wreck; contracts that place a prepared vessel or station do not spawn it either | WP-37 / 38 | `TemplateEnvironment::{expungeKerbal, spawnRecoveryVessels}`, `ContractsEnvironment::spawnPreBuiltShip` | M | none | nothing |
| 52 | Clicking a hatch does nothing (crew transfer and EVA by hatch; the part window and the keys work) | WP-32 | `CrewHatchEnvironment` | M | Unreal | nothing |
| 53 | Procedural fairings: panels vanish instead of flying off, the payload is not held, a closed fairing and a closed cargo or service bay do not shield what is inside from the air; drag of fairings, inflated heat shields and robotic parts does not follow their shape | WP-27 | `ModuleProceduralFairing::Hooks`, `ModuleCargoBay::Hooks`, `DragCubeList::Hooks` | M | none | nothing |
| 54 | Buildings cannot be damaged or destroyed, and repaired | WP-36 / 42 | `DestructibleBuilding`, `SpaceCenterBuilding::findDestructibles` | M | none | nothing |
| 55 | KerbNet (the map seen from the vessel, with terrain, biome and resource modes) is not hosted | WP-43 | `KerbNetEnvironment` | M | Unreal | nothing |
| 56 | The highest peak of a body counts as 0, so the altitude band of some science contracts is lower than KSP's | WP-38 | `highestPeakProvider` | M | none | nothing |
| 57 | A comet that breaks up in the atmosphere leaves no fragments | WP-09 | `CometManager::{explodeWithDebris, cometFragmentDynamicPressureModifier}` | M | none | nothing |
| 58 | Robotic parts do not renew automatic struts when they move; a docked port does not turn by its rotation axis in the picture; the far end of struts and fuel lines is not moved to where they end | WP-25 / 52 | `ServoEnvironment`, `LinkedMeshEnvironment::rig` | M | Unreal | nothing |
| 59 | A kerbal does not turn with the mouse, joystick axes do not move one; a vessel cannot be renamed in flight; the plaque of a flag cannot be entered; no "world first" notice | several | `EvaEnvironment`, `CommandEnvironment::renameVessel`, `CareerEnvironment::worldFirstMessage` | S | Unreal | nothing |
| 60 | Breaking Ground surface features are not placed, and ground science parts cannot be placed by a kerbal | WP-52 | `RocEnvironment`, `KerbalEVA::groundSciencePartAt` | L | game (DLC) | row 38 |
| 61 | Making History in a running mission: nodes that create vessels or break parts only record it, created launch sites and camera modes are missing | WP-54 / 55 | `ActionCreateEnvironment`, `NodeLibraryEnvironment`, `LaunchSiteSituation::SceneHooks` | M | game (DLC) | user owns a copy of the DLC |

Found or left by WP-FIX-24 (core):
- The contract craft files of the mirror are empty, so CI cannot test the three construction contracts (user's decision whether to add the game's files).
- Construction contracts: meeting their parameters by building or repairing in a spacewalk is not tested.
- Firework launcher: drawn, sounded and coloured in Unreal (WP-UE-72; deviations in `ue5/STATUS.md`).
- Flight screen: the gauges for pitch, yaw, roll and translation are in (WP-UE-72).

## Ten next packages (no Unreal, no decision needed)

1. **Run the dormant part modules in flight**: done in WP-28c (`core/STATUS.md`), with the exhaust half of item 5.
2. **Communication network in the hosted game** (M). Build the network with the KSC and ground stations, run it each frame and let probe
   control and science transmission follow it, with missions and saves obeying the difficulty setting. Tests: a probe behind Kerbin loses
   control and regains it; link strength against a Python reference; a career save round trip.
3. **Fuel and crew transfer** (M): done in WP-43b (`core/STATUS.md`) and WP-UE-14f (`ue5/STATUS.md`).
4. **Settings and key bindings** (M): done in WP-50b (`core/STATUS.md`) and WP-UE-50 (`ue5/STATUS.md`). A view of the game settings and input bindings the shell can list and change, written to `settings.cfg`.
   Tests: byte round trip of `settings.cfg`; a rebound key drives the flight through `capi`; defaults against a reference from the C#.
5. **Docking targets and exhaust damage** (S). Fill the docking node's target hooks, host the same-vessel joint, and port the engines'
   exhaust ray damage. Tests: target and relative values against geometry; a part held in a plume heats and explodes at the C# rate.
6. **Lights and colour changers, core half** (M). DONE by WP-48a (STATUS "WP-48a"). Port `ModuleLight`, `ModuleColorChanger` and `ModuleStatusLight`, their actions and
   electricity use, and publish state per part. Tests: a Python reference over every stock MODULE node, 0 ULP on curve values.
7. **Flight information panels, core half** (M): done in WP-43d (`core/STATUS.md`, `kspcore_panels.h`); the Unreal half is open. View models for the vessel, planet and crew information, temperature gauges, action group
   panel and warp / date readouts. Tests: each number against an independent computation from snapshot data over a scripted flight.
8. **Transfer planner** (M). The numbers of `TransferTypeSimple` and the maneuver tool: departure time, angle and burn for a chosen body. Core done (WP-07b, `kspcore_transfer.h`); the Unreal window is open.
   Tests: against a Python reference from the C#; a warp to the window followed by the burn produces an encounter in core.
9. **Asteroid and comet bodies**: the core half is done (WP-09b). Open: drawing in Unreal, comet fragments, geysers and dust, the
   Sentinel telescope scenario's `Start`, `MessageSystem` (read state, saved messages).
10. **Cameras, rest** (S). Core done by WP-47b. Left: the Unreal shell uses `kspcore_scene_camera_*`; the serialized FlightCamera /
    InternalCamera values (`core/STATUS.md`, WP-47b); cutscene cameras.

## How the percentages are computed

`.github/workflows/progress.yml` runs `port/tools/build_data.py` from the site repository `petmav/petmav.github.io`: for every `WP-NN` row, lines
of the package (`work_packages.csv`) times the fraction in `progress.csv`, summed, over all lines. `WP-59` (dropped code) and every `WP-UE-*`
row are not counted.

| | before this audit | after |
|---|---|---|
| overall | 58.66 % | 59.44 % |
| simulation core | 94.50 % | 95.66 % |
| engine shell (`WP-NN` rows) | 12.01 % | 12.31 % |
| mean of the 18 `WP-UE-*` rows (not on the page) | 90.06 % | unchanged |

**Rescored 2026-12-24** (`analysis/tiering/RESCORE-2026-12-24.md`, with the evidence per group of files): the screen and drawing packages now count
what a player can use in Unreal, after #135 was merged; before, `WP-UE-*` work counted nowhere. 13 packages were judged again by groups, and 12 flight
packages that stood close to 1.0 were lowered for gaps a player would notice (for example WP-07 without `TransferMath.cs`, WP-08 without the alarm
clock). Overall 59.52 % to 66.20 %. These are judgements, not measurements. WP-20, 22, 23, 26 and 28 go up again with the open packages WP-28c and
WP-FIX-18 to 21, WP-18 with WP-FIX-22, WP-04 with WP-FIX-20: the pull request that closes a gap also sets the new value.

## Changes to `progress.csv`

The shares "by citation" use the method of `core/STATUS.md` "WP-44b" (lines of the C# methods that a `File.cs:line` comment falls in), re-run for
this audit with its own method finder on the WP-44b merge (`df6a30f9`) and on this tree. It is an estimate from citations, not a behaviour check.

| Package | Old | New | Reason |
|---|---|---|---|
| WP-22 | 1.0 | 0.95 | `ModuleAblator`, `ModuleCoreHeat`, `ModuleActiveRadiator` per-tick methods have no caller in the hosted flight |
| WP-23 | 1.0 | 0.98 | engine exhaust damage is a flag only (`module_engines.cpp:741`) |
| WP-25 | 1.0 | 0.98 | same-vessel joint not wired (`core/STATUS.md` WP-UE-02e, still true); the target hooks: WP-FIX-20 |
| WP-28 | 1.0 | 0.9 | generators, alternators, converters, drills have no caller in the hosted flight |
| WP-35 | 1.0 | 0.97 | the lab and environment sensor ticks have no caller |
| WP-39 | 1.0 | 0.95 | the hosted game runs no network (`core/STATUS.md` WP-54e, grep of `src/host`) |
| WP-43 | 0.13 | 0.15 | by citation 0.122 then, 0.143 now (WP-UE-04d, 14b, 46c) |
| WP-47 | 0.28 | 0.31 | by citation 0.295 then, 0.324 now |
| WP-50 | 0.75 | 0.74 | by citation 0.74; the settings pages are done (WP-UE-50); what is left is the mouse event components |
| WP-55 | 0.6 | 0.89 | by citation 0.89; WP-54c emptied the deferred lists of the node library |

Left as they were although below 1.0, because no evidence for another number was found: WP-20, 29, 32, 33, 34, 38, 40, 41, 42, 44, 45, 46, 48, 49,
51, 52, 53, 54, 56, 57, 58 and all `WP-UE-*`. Their values were not re-derived line by line (not checked). The `uenext` branch carries higher
values for WP-UE-14 and WP-UE-16; they belong to that branch's merge.
