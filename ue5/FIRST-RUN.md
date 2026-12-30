# First Unreal session with everything that waited

Six pieces of work were combined and compiled without starting Unreal: smoke and flames, the flight display, the game's light, the editor, the career
screens, the debug window with music and sounds. This is the plan for the first start. What each piece does and lacks is in `STATUS.md`.

**Since 2026-12-30 Unreal may be started again** (the user's decision; the PC had stopped several times in December when Unreal started under load, its
memory now runs slower). Still: only one Unreal process at a time, and a compile counts as one. Never build while the editor or the game runs.
What a reading of the code found before this session, and what to watch for because nobody could try it, is in `REVIEW-FIRST-RUN.md`.

## Added later: the game's halls (WP-UE-47)

Before the start: the folder needs `ue5\GameAssets\editor_halls` (`ue5\Tools\README.md`), and `ue5\Scripts\create_materials.ps1` must have run
once after the build (four new materials `M_KspHall*`; commit them). Look at, in the VAB and in the hangar:

* the hall stands around the ship, the floor is under it, nothing floats or is turned;
* brightness: neither black nor white; lit windows and lamps glow; no checkerboard or grey default surfaces;
* the camera stays inside the walls and below the roof at any distance (wheel, right drag, middle drag);
* the ship is lit from the side of the hall's lights and is not much darker or brighter than the room;
* part icons stand on the button's background, not on black; the part under the pointer has a green rim, not a green fill;
* the labels "Function", "Profile", "Resource", "Maker" are whole.

## Added later: mode buttons, fuel and crew transfer (WP-UE-14e, -14f)

On the launch pad with a ship that has two tanks and a second part with seats, for example the Slim Shuttle:

* lower left: four buttons with pictures. The second one (docking): two lamps LIN / ROT come up, the stages stay; `Space` switches between the lamps and does not
  stage; the same button goes back. The first one hides and shows the stages;
* right click on a tank, then `Alt` and right click on another one: two windows side by side. "Out" in one: its bar falls, the other one rises, both rows
  show "Stop". Drag a window; "PIN" it and click into the sky: only the pinned one stays;
* click the cockpit's hatch, "Transfer": the cabins glow light green, the cockpit orange. Click a cabin: the kerbal is there in the crew list. Again, then
  `Esc`: nothing moves and the pause menu stays closed.

## Added later: kerbals outside (WP-UE-32)

Before the start: `ue5\GameAssets\eva` must hold `models.json` (`ue5\Tools\README.md`). Use a low ship, for example the Jumping Flea
(step 40): the pod's own ladder ends at the pod, so from the 25 m high Kerbal X there is no way down but a fall. On the launch pad:

* at the lower right is a list of the crew. Point at the pod's hatch: it turns green and a hint appears. Click it: a small window with the crew and "EVA";
* press "EVA": the kerbal hangs on the ladder beside the hatch, right way round, with helmet, backpack and face, no holes, nothing grey;
* `W` / `S` climb, `Space` lets go. On the ground the soles touch it. `W A S D` walk, `Left Shift` runs, `Space` jumps;
* the arms and legs move smoothly, the change from standing to walking has no jump, no bone stretches;
* `U`: the lamp lights the ground ahead, best seen at night. `O`: helmet off (on the pad only). `P`: the parachute, while falling from a height;
* walk back to the ladder: "[F]: Grab" is shown; `F`, climb up; at the hatch "[B]: Board", then `B`. The crew list has the name again;
* in orbit: `R` switches the jetpack on, `W A S D` with `Shift` / `Ctrl` fly; white puffs come from the pack's nozzles on the side away from the movement;
* the right mouse button on the kerbal opens its part window;
* kerbals of other suits (a save with vintage, future or slim suits), men and women: the right suit, the right head.

Later in the VAB (WP-UE-41b): right click on a fuel tank and move the amount sliders, choose another variant; "Groups" on the tool bar, click a
part, choose a group, add and remove an action; pick a branch up and save it on the tab "Sub", take it again, delete it; in the craft list
click a ship's name.

## Before anything starts

1. Stop everything heavy: builds, tests, other agents, picture and language models. Nothing else may use the graphics card.
2. Commit and push all open work, in every folder. Files written shortly before a stop can come back empty.
3. (The hold file `D:\Projects\.ue-hold` was removed on 2026-12-30.)
4. Work in a folder that has this branch (`uenext`, or `main` after its merge) and the extracted game files, `ue5\GameAssets`. The main
   folder `D:\Projects\KSP-UE5` has all of these files but one: `scene_light.json`. It is needed for step 1c and test group 16 only. Copy it from `D:\Projects\wt-wpue11e\ue5\GameAssets\`, or make it with
   `harness\tools-cache\venv\Scripts\python.exe -I ue5\Tools\extract_scene_light.py --game <game copy> --out ue5\GameAssets`.
5. Build, in this order (no Unreal start; about 20 minutes each on a busy PC):

   ```powershell
   powershell core\run_tests.ps1 -BuildOnly
   .\ue5\Scripts\build.ps1 -MaxActions 6 -Module 'KspFxRender+KspCoreBridge+KspUi+KspShell+KspUe5+KspUe5Editor'
   ```

   Use this script, not the engine's own build command: `KspFxRender` is new, and only the script adds it to the list of modules the editor reads.
   Without that the editor asks for a rebuild at the start.

If the PC stops: write down the step and the time. After the restart run `git status`, and look for files of zero bytes or full of zeros among the last
written ones. Repeat only the step that was open.

## 1. Regenerate

`ue5\Scripts\create_materials.ps1` starts Unreal twice without graphics (recorded: 10 s to 6 min). It writes `ue5\Content\Ksp\Materials`.

| Step | Files | Why |
|---|---|---|
| 1a. Must be made again before step 1c and test group 16; may wait for everything else | `M_KspOpaque`, `M_KspMasked`, `M_KspTranslucent`, `M_KspAdditive`, `M_KspUnlit`, `M_KspUnlitTranslucent`, `M_KspOcean`, `M_KspScaled`, `M_KspScaledFade`, `M_KspScatter`, `M_KspScatterCutout`, `M_KspGammaLight`, `MPC_Ksp` | the committed files were made before two pieces of work met. They look right as long as the game's light is off, which is the default. The new ones know both kinds of light |
| 1b. Written by the same script too; nothing about them changed | all other `M_Ksp*` and `T_Ksp*`, with the editor's `M_KspEditorGhost`, `Gizmo`, `Highlight`, `Marker` | their generators did not change. The files still differ in bytes |
| Not made any more | `M_KspParticle*` | smoke and flames are drawn by own shader code now (`KspFxRender`), which compiles at the first start |

To keep the risks apart: do steps 2 to 4 first **with the committed files**, then run the script, look at one flight again (nothing may look different),
and commit the new files. If something looks different, `git checkout ue5/Content/Ksp/Materials` brings the old ones back.

1c. The game's own light is not finished and off. To see it after the script: open the console in a flight (the key left of `1`), type `ksp.Light 1`, and
compare ground, water, trees and the craft with `ksp.Light 0`.

## 2. One plain start, alone

```powershell
.\ue5\Scripts\fly.ps1 -Menu
```

The first start compiles shaders: expect some minutes at a full processor, later starts take half a minute. Wait for the main menu, touch nothing for two
minutes, then press "Quit". Good: seven menu entries, no error window. The log is `ue5\Saved\Logs\fly.log`; look for `Error` and `missing`.
To keep the load lower, let 8 compilers work instead of 16; the first start then takes longer:

```powershell
.\ue5\Scripts\fly.ps1 -Menu -Extra '-ini:Engine:[DevOptions.Shaders]:PercentageUnusedShaderCompilingThreads=75'
```

If a screen "The game stopped" comes instead of the menu, it names the reason: write it down. "Main menu" tries again, "Quit" ends.

If this start stops the PC, end the session here. The tests and the click list need the same start.

## 3. Automation tests, in small groups

`.\ue5\Scripts\test.ps1 -Filter '<names>'`, with `-Render` where the table says so. The log is `ue5\Saved\Logs\automation.log`. Times are the tests' own
times of earlier runs; each start adds half a minute to two minutes. 68 tests in total. Commit `ue5\timings.log` now and then.

Without graphics first:

| Group | Names | Tests | Time | Ran before |
|---|---|---|---|---|
| 1 | `KspUe5.Bridge+KspUe5.Sim+KspUe5.Precision+KspUe5.Spike` | 7 | seconds | yes, green |
| 2 | `KspUe5.Slice` (alone, or the comparison program is not started) | 2 | 35 s | yes, green |
| 3 | `KspUe5.Input` (alone, same reason) | 3 | 20 s | yes, green; new in it: the function keys, input of held screens |
| 4 | `KspUe5.Shell+KspUe5.Camera+KspUe5.Hud` | 3 | 35 s | yes, green; the menu behind it is new |
| 5 | `KspUe5.Debug+KspUe5.Audio` | 5 | 1 min | **never** |
| 6 | `KspUe5.Career` | 4 | 1 min | **never** |
| 7 | `KspUe5.Editor` | 2 | 1 min | **red in their one run**, changed since |
| 8 | `KspUe5.FlightScreen` | 9 | 1 min | yes, green, except `PartCycles`: no recorded run |

With `-Render`:

| Group | Names | Tests | Time | Ran before |
|---|---|---|---|---|
| 9 | `KspUe5.Parts+KspUe5.Terrain` | 7 | 30 s | yes, green |
| 10 | `KspUe5.Textures` | 3 | 5 s | yes, green |
| 11 | `KspUe5.Scenery` | 5 | 25 s | yes, green |
| 12 | `KspUe5.Sky` | 6 | 25 s | yes, green |
| 13 | `KspUe5.Ocean+KspUe5.Scatter+KspUe5.Map` | 3 | 1 min | yes, green |
| 14 | `KspUe5.Effects` | 7 | 3 min | yes, green |
| 15 | `KspUe5.Editor`, then `KspUe5.FlightScreen` (again, now with pictures) | 2, 9 | 2 min | see groups 7 and 8 |
| 16 | `KspUe5.Light` (after step 1, needs `scene_light.json`) | 2 | 1 min | `Flight` green, **`Surfaces` always red** |

A test that lacks its files or a renderer says "skipped" in the log and counts as passed: search the log for `skipped`. `KspUe5.Slice` and
`KspUe5.Input.DeviceParity` compare a number with the program without Unreal: `2c4ae66445a41c81` for the small rocket, `1d5bfde53474dab6` for the Kerbal X.
Group 16 may stay red; it does not touch what a player sees with the light off.

## 4. Click list

Start with `.\ue5\Scripts\fly.ps1 -Menu -Sound -TimeoutMin 120`. Do the parts in any number of sittings. Write down each step that shows something else.
After 120 minutes the script ends the game by force, without saving. Without `-Sound` there is no sound at all.

- **Loading screens.** The first one of each kind may stay for minutes with "Preparing shaders, 1234 left. This happens once."; the number has to fall. If the
  number stands still for five minutes, that is a fault.
- **"The game stopped"** is the shell's own screen for a scene that could not be loaded. Write down its text; "Main menu" goes on.
- **A refused command** shows its reason in a window or a yellow line. A button that does nothing and says nothing is a fault.
- **The key left of `1`** belongs to the game (it resets the camera) and also opens Unreal's console, a line at the bottom. While it is open the ship gets no
  keys. Press the key again until the line is gone.

### Main menu

1. Look at the menu. There are seven entries: "Start pad-to-orbit sandbox", "Vehicle Assembly Building", "Spaceplane Hangar", "New game", "Load game",
   "Resume quicksave" (grey without a quicksave), "Quit". The menu music plays.

### A new sandbox game

2. Press "New game". A window asks for a name and a kind of game. "Start" stays grey or refuses until there is a name.
3. Click into the name field (it does not have the keyboard by itself), type a name, choose "Sandbox", press "Start". A loading screen comes, silent.
   Then the space center: buildings and sky, a bar with the date and buttons. The view does not jump at the start.
4. Hold the right mouse button and move: the view turns around the space center. Turn the wheel: nearer and farther. The mouse pointer stays visible.
5. Look at the bar: "Research and Development", "Mission Control" and "Administration" are grey. Everything else can be pressed.

### Editor

6. Press "Vehicle Assembly Building". After loading: the game's assembly building (WP-UE-47; a plain grey hall with a grid where `ue5\GameAssets\editor_halls` is missing),
   parts at the left with pictures, stages at the right.
   Parts and hall are neither black nor glaring white.
7. Click a command pod in the list. It hangs at the pointer. Click in the hall: it stays.
8. Take a fuel tank, move it under the pod. It is see-through until it fits and snaps on. Click to attach it. Add an engine and a parachute.
9. Press `X` for symmetry (the number at the button changes) and put four fins on the tank. All four appear. Press `C`: angle snap goes on and off.
10. Try "Offset", "Rotate" and "Root" (keys `2`, `3`, `4`), then "Place" (`1`). Arrows or rings appear at the part and move it.
11. Press "Undo" twice and "Redo" twice. The ship goes back and forth.
12. Press "CoM", "CoT", "CoL": a marker appears for each. Look at the stage list: delta-v per stage is shown. Press "+ stage", then "x" at the empty stage.
13. Type `tank` in the search field. Only matching parts stay. The letters do not trigger any key command. Click a category: the field is empty again.
    Try the sorting "Name", "Mass", "Cost" and the groups "Function", "Profile", "Resource", "Maker". After typing, click once into the hall before you use
    keys again.
14. Click a part with the right button, short. Its window opens with its title. Change a switch or a slider: the value stays changed.
15. Tab "Crew": seats of the pod with a kerbal. "Clear", "Fill", "Reset" work. Tab "Engineer": a list of warnings, or "All checks passed."
16. Take a part off the ship, so that it hangs at the pointer. Click with it on the button "drop the held part here (delete)" under the part list (it is always
    there), or on any part in the list: the part is gone.
17. Give the ship a name and press "Save". Press "New", then "Open": the ship is in the list. "Load" brings it back.
18. Change something and press "Exit". The question "Unsaved changes" comes. "Cancel" stays in the editor.

### Launch

19. Press "LAUNCH". If a check has a complaint, it is shown and can be answered. The loading screen comes, then the ship stands on the pad.
    It is quiet: a low wind, no music.
20. Look at the ground and the ship: normal brightness, shadows, nothing grey and flat.

### Flight

21. Press `T` (stability on), `Z` (full throttle), `Space`. The engine runs, with sound. A staging click is heard.
    The flame is bright and starts at the nozzle, without square layers.
22. Fly up to 1 km. A light grey smoke trail stays in the air over the pad. It does not follow the rocket. Buildings hide the smoke behind them.
23. Look at the displays: navigation ball, speed, altitude and stages follow the flight. Drag with the right button: the camera turns. `V` changes its mode.
24. Click a part with the right button. The window has the part's title. A reaction wheel shows its mode as a button: each click gives the next one.
    A parachute shows its state.
25. Press `.` and `,` a few times (faster and slower time). The message about it is one line that is replaced, not a growing list.
26. Press `F5` (saves), fly on, hold `F9` (loads). The flight is back at the saved place. The colours of the picture do not change at `F5` (Unreal's own
    debug view was on that key).
    While the ship rolls over the ground or falls towards it the game refuses to save. A line on the screen says so.
27. Press `Escape`. The pause menu comes, the wind stops. "Resume": it returns.
28. `Escape`, "Revert": "to launch" puts the ship back on the pad. Again "Revert", now to the assembly building: the editor opens with this ship.
    Leave it with "Exit": the space center comes, not the main menu.
29. Crash a ship on purpose into the water or the ground. Smoke and flashes are hidden behind solid things and under water.

### Map

30. In flight above 10 km press `M`. The planet, the orbit line and the ship's icon are there. The icon fits the kind of vessel.
31. Look at the filter buttons: the number of vessels stands under each. Switch one off: those icons go.
32. Move the pointer onto a dropped stage. Its orbit line shows only while the pointer is there.
33. Click on the orbit, add a maneuver, pull a handle. The burn display shows time and delta-v. `M` leads back to the ship.

### Space center

34. `Escape`, "Space Center". The view of step 3 comes back. The game was saved.
35. Press "Launch Pad": the list has the ship of step 17. Press "Launch". If the first ship still stands there, "LaunchPad not clear" is shown. Only cancelling
    is possible. The space center's music goes on while the question is open.
36. Press "Tracking Station". The background is black, only the list is there. The vessel is in it with "Fly", "Recover" (only at home) and "End mission". Press "Fly": the flight goes on.
    Come back and press "Recover": a summary with "Continue". "Back to the Space Center" leaves.
37. Press "Spaceplane Hangar": the other hall. "Exit" leads back.

### Career

38. "Main menu", "New game", a second name, "Career", "Start". The bar shows 25000 funds, science 0 and the date. All buildings can be pressed.
    If "Career" is grey, the reason stands beside it.
39. "Mission Control": press "Accept" at the first offer. It is under "Active" now.
40. Close the game's window for a moment and copy `harness\inputs\Ships\VAB\Jumping Flea.craft` into `ue5\Saved\ksp\saves\<name>\Ships\VAB`. Start again,
    "Load game": the save is the first in the list, with the same funds. (Or build a pod with a small solid booster in the editor.)
41. "Launch Pad": launch the Jumping Flea. A ship with parts that are not researched yet is grey and says why.
42. In flight, click the pod with the right button and take a crew report. A dialog shows the result. Press "Keep".
43. Fly, land with the parachute. `Escape`, "Recover vessel". The space center comes with a summary: science, funds. Press "Continue". The bar has the new sums.
44. "Research and Development": press "Show" at a node, then research it. With too little science it is grey.
45. "Astronaut Complex": hire an applicant. The funds go down. "Upgrade facilities": what is too expensive is grey.
46. "Main menu", then "Load game": funds and science are as before.

### Sounds

47. At the space center: a day or a night sound by the time of day, and music. Open "Mission Control", "Research and Development", "Astronaut Complex" and
    "Administration" one after the other: each has its own music, and closing it brings the space center's back.
48. In the assembly building and in the hangar: the hall's own sound and building music. Attaching and removing a part makes a sound.
49. In flight: the wind gets weaker with height. High above the planet, space music starts.
50. Leave to the main menu: its music plays, nothing of the flight is left over.
51. Read `ue5\Saved\Logs\fly.log`: lines that begin with `audio:` name every missing sound file.

### Alt+F12

52. In the main menu, before any game: press Alt+F12. A window opens at the left. Type `/help` and Enter: a list of commands. It also says that there is no
    game yet. Alt+F12 closes it.
53. On the pad: open it, type `/help`, Enter. Arrow up brings the line back, arrow down empties it.
54. With the cursor in the line, press `Z`, `T`, `Space`, `W`. Only letters appear. The ship does nothing.
55. Press `Escape`: the window closes, the pause menu does not come. Now `Z` gives full throttle again; `X` cuts it.
56. Page "cheats": switch on "infinitepropellant" and "nocrashdamage". Fly: the fuel does not go down. Switch them off again.
57. Page "physics": change a number and press Enter. Its name turns yellow. "reset all" brings it back. Drag the mouse over the window: the camera stays still.
58. Page "kerbals": names with "remove". Page "contracts": in a sandbox game a yellow line says that there are none; in the career game contracts with buttons.
59. Open it in the editor too. The pointer over the window does not turn the hall and does not take a part.

## Known gaps, not faults

- The editor has no page for action groups, no amounts of fuel before launch and no part variants.
- The windows are plain lists, not the game's artwork. The hall has no crew, no trucks and no moving cranes, and the ship throws no shadow on its floor.
- The tracking station is a list without a map. The space center always shows its largest buildings.
- There is no settings screen. Volumes come from `settings.cfg`.
- The space center cannot be left for the launch pad while a ship stands there: recover it first.
