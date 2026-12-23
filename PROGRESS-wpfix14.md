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
