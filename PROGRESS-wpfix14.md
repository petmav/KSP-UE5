# WP-FIX-14: taking a save changes the flight that is being saved

Branch `wpfix14`, worktree `D:/Projects/wt-wpfix14`, base int12 (`9920ba6a`).

## 2026-12-24
- 04:08 Reproduced: `capi.kerbalx_orbit`'s flight ends on `1d5bfde53474dab6` without and `b3eeaa4928b96a2a` with the autosave.
- First frame that differs: 15001, the frame after the save. First field: the vessel list. The three launch clamp vessels
  ("Kerbal X Debris", unloaded, landed on the pad) are gone. The flown ship, the bodies and the sun are bit-identical.
- Cause: `FlightState::FlightState()` (`core/src/vessel/flight_state_live.cpp:56-58`) marks landed debris at the KSC with
  `SetAutoClean`, and `Vessel::Update` (`vessel_flight.cpp:68`) removes an unloaded vessel with that mark. KSP does the same:
  `FlightState.cs:57-67`, `Vessel.cs:3003`, `ProtoVessel.cs:1163`, `GameSettings.cs:997` (`DECLUTTER_KSC = true`).
- With `DECLUTTER_KSC` off, 1 autosave, 156 saves (every 97 frames) and 150 quicksaves (every 101 frames) each give the same hash on all
  15206 frames, and the save file written at frame 15100 has the same text except the game's `Seed` (drawn from the clock).
- Next: the same comparison over every capi test with saves injected at three places of the frame, and over more craft.

## Wider search for a second cause (decluttering off, saves injected every 37-50 frames)

- 49 stock craft, 1600 frames each with staging, action groups and physics warp: no save / save after the frame / save in the coroutine phase give the same per-frame log for all 49 and the same final `.sfs` for the 46 that finish.
- Decluttering on: the `loaded` column (loaded vessels and every part pose) is the same for all 49; what differs is the marked landed debris (`cln = True`, `clnRsn`) and its removal once unloaded.
- `capi_audio` and `capi_flight_followups` differ only after a plain scene change to the space center: the new scene starts at the UT of the game's last `Updated()` state, so a save before it moves that UT.
- Separate finding, no save involved: Dynawing, Mallard and Viewmatic Survey Satellite crash (access violation) when an action group or button plays an animation whose clip is missing (`src/modules/animation_modules.cpp` `UpdateAnimSwitch` :149, `PlayDeployAnimation` :883). The GameData mirror has 0-byte `.mu` placeholders, so no clip exists; KSP would log a NullReferenceException (`ModuleAnimateGeneric.cs:218`). Not fixed here.

## Later on 2026-12-24

- AddressSanitizer in WSL with saves injected: four classes of reads of freed memory (science stream and snapshot, `ProtoVessel::Clean`'s reason, dropped fuel lines,
  the kerbal's ladder part). Only the first two need a save. None moved a value. All fixed; details in `core/STATUS.md`, WP-FIX-14.
- Two of my own runs tested old code: `rsync -a` keeps the Windows file time, so ninja saw nothing to do. Sources are touched after the copy now.
- Gate `capi.save_twin_plain / _saves / _autosave`. The Aeris 3A was the first choice for the ground leg: its jet runs out of air after 2 s, because no host code
  sets `ModuleResourceIntake::findModelTransform`. The Bug-E Buggy drives instead.
- int12 merged (WP-FIX-12, WP-FIX-13, main). `onVesselDestroy` is sent for the removed clamps since then; the gate expects one each.
- Autosave default left off: KSP's own debris rule moves `1d5bfde53474dab6`. For the main session to decide.
- First full gate, before the quicksave part and int13 (code of `e51a0814`): ctest 126 passed, 0 failed, 2 skipped (`capi.eva_real`, `capi.career_real`), orders 11 and 27 1259 cases, pr_review 0 failing, `2c4ae66445a41c81`.
- From WP-FIX-17: `kspcore_game_quicksave` said yes for a refused save when an older quicksave existed. It answers from the save itself now; a file that cannot be
  written is no save either. int13 (`463fbf5b`) merged, then main (#132, #130).
- Final gate on `d7294941`, fresh build: ctest 128 passed, 0 failed, 2 skipped; orders 11 and 27 1260 cases each; pr_review 0 failing; hashes `2c4ae66445a41c81` and
  `1d5bfde53474dab6` not moved. Table in `core/STATUS.md`.
