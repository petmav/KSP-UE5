# The Unreal code that has never run, read before its first start

2026-12-24, branch `uereview` on `uenext`. Read: the difference to `main` under `ue5/` (editor, career screens, debug window, sounds, effects, light, flight
display, tests, scripts), what it calls in core, and the engine's source where its behaviour decides. **Nothing was started: Unreal is on hold.** "Certain"
means that the code cannot do anything else, not that somebody saw it. The fixes compile and link (all six modules, 105 build steps, 2026-12-24 17:19). Files without a folder are in `Source/KspShell`; line numbers are those of this branch.

## Would have stopped or spoiled the first session (fixed)

| # | Where | What the player gets | How sure | Fix |
|---|---|---|---|---|
| 1 | `Config/DefaultInput.ini` (engine: `BaseInput.ini` 37-54, `PlayerInput.cpp` 475) | Unreal's debug keys work in a `-game` session and lie on KSP's keys. `F5` (quicksave) changes the picture to the shader complexity view and starts to compile its shaders, `F9` (quickload) writes a screenshot, `F1` shows wireframes, `F2` no light, `F11` changes to full screen. `F3` was the only way back | certain | the bindings are cleared, `F11` belongs to the game. Tests so far pressed keys behind this layer |
| 2 | `KspInputDevice.cpp` 222, `KspSceneDirector.cpp` 244, 598 | keys and mouse movement of a menu or a loading screen all arrive in the first frame of the next scene: the name typed for a new game stages the ship or opens the map, the camera jumps | certain | `Forget()` while core's frames are held |
| 3 | `KspInputDevice.cpp` 175, 301-321 | typing in any text field but the debug window's (editor search, ship name, Unreal's console) also flies or edits the ship | certain | keyboard keys are not core's while a text field has the keyboard |
| 4 | `KspSceneDirector.cpp` 100, 196, 612 | a start that fails, or a sim that stops, leaves an empty black window. The reason is in the log only | certain | screen "The game stopped" with the reason, "Main menu", "Quit" |
| 5 | `KspSceneDirector.cpp` 339 | when core refuses a scene inside a frame, "Loading..." stays for ever | likely | after 20 s and 300 frames without a request: screen of point 4 |
| 6 | `KspSceneDirector.cpp` 330 | the first loading screen stands still for minutes while shaders compile and looks like a hang | certain | the number of open shaders is shown |
| 7 | `KspCareerShell.cpp` 151 | a refused change (tracking station, hall, "Fly", main menu) closes the window first and then does nothing: an empty screen | certain | the window comes back with the reason |
| 8 | `KspSceneDirector.cpp` 627, 719, 763, 805 | revert, quickload, leaving: a refusal closes the pause menu without a word | certain | the reason is shown, "Cancel" leads back |
| 9 | `KspEditorScreen.cpp` 321 and its callers | launch, save, new ship, exit and the launch checks answer 0 with a reason: nothing happens on the screen | certain | a dialog with the reason |
| 10 | `KspAudioSubsystem.cpp` 138 | the main menu is silent: no frames run there, and the music needs several updates | certain | updates run in the main menu |
| 11 | `KspCareerShell.cpp` 409, `KspUi/KspPanel.cpp` 92 | every click in a long list (saves, contracts, technology) jumps back to the top | certain | the position is kept |
| 12 | `KspCareerShell.cpp` 144 | a click is lost now and then: the panel is built again when the date changes, also between press and release | likely | no rebuild while the button is down |
| 13 | `KspCareerShell.cpp`, new game | after a refusal ("name taken") the field loses the keyboard after one letter | certain | the refusal stays until the next try |
| 14 | `KspUi/KspEditorUi.cpp` 437, 526 | a click on a category filters the parts, but the old search text stays in the field; the "Engineer" tab makes a new text widget in every frame | certain | the field follows the state; built at a change only |
| 15 | `KspEditorScreen.cpp` 73 | the editor's widgets keep pointers to the destroyed screen; Slate may still deliver a click to them in the same frame: a crash | likely | callbacks are cut and the widgets switched off first |
| 16 | `KspSimSubsystem.cpp` 386 | the wheel zooms the flight camera through the pause menu and the science dialog | likely | both count as "pointer over a window" |
| 17 | `KspSceneDirector.cpp` 839 | the world flashes up for one frame between two full screens | likely | the new screen is attached in the same frame |
| 18 | `KspEditorScreen.cpp` 92 | `Delete` and the other editor keys act on the ship behind an open question ("Unsaved changes", the craft list) | certain | an open question takes the keyboard |
| 19 | `KspSceneDirector.cpp` 468 | "Recover vessel" can be pressed while the game cannot be saved (rolling, engines on): the menu closes and nothing happens | certain | grey with "(not possible now)", as "Space Center" |
| 20 | `KspDebugSubsystem.cpp` 90 | Alt+F12 while the camera turns: after closing the window the mouse pointer stays hidden | likely | the pointer stays on |
| 21 | `KspUi/KspEditorUi.cpp` 71 | a drag that began in the hall and ends on the symmetry button changes the symmetry | certain | only a press on the button counts |
| 22 | `KspUi/KspEditorUi.cpp` 500 | a crew seat stays chosen after its part was deleted; the next click on a kerbal does nothing | certain | the choice goes with the part |

The automation tests that cover part of this are in `KspUe5.Input` (function keys, forgotten input). The others need a person: `FIRST-RUN.md`, click list.

## Looks like a fault, is none

- The tracking station has a black background: the session runs in the engine's empty map, and the list is all there is.
- The main menu, the loading screens and "The game stopped" are plain text. KSP's pictures for them are not extracted.
- `KspUe5.Light.Surfaces` is red. It was red in its only runs; the light it checks is off.

## Open: look at these in the first session

None of them stops a session. Not changed, because reading does not settle them or because a player hardly meets them.

| Where | What may happen | How sure |
|---|---|---|
| `KspEditorScreen.cpp`, `KspEditorScene.h` 65 | crew, stages and the report are read in every frame; a material instance stays for every ghost and colour ever shown. Slower and larger over a long building session | likely, small |
| `KspAudioSubsystem.cpp` 157 | a music track is read and unpacked in the frame that starts it: a pause of some tenths of a second, and about 40 MB per track for the rest of the session | likely |
| `KspCareerShell.cpp` 379 | the bar reads all buildings in every frame | certain, small |
| `KspUi/KspHudMission.cpp` 100 | the dialog at the end of a mission may come again after a scene change | a guess |
| Unreal's console | the key left of `1` resets KSP's camera and opens the console as well | certain |

No fault was found in core. Its refusals come with a reason (`game_host.cpp` 3451-3552), which the points 7 to 9 now show.

## Load at the first start

The engine compiles shaders with half of the processor's threads (`BaseEngine.ini`, `PercentageUnusedShaderCompilingThreads=50`): 16 compilers at once on this PC.
`FIRST-RUN.md`, section 2, has a command that takes 8. It costs time only.

## Checked and found in order

- Order: every subsystem that uses the sim ticks after its frame, and all of them stand still while a scene loads.
- Lifetime: scene director, career shell, part window, debug window and sound mixer take their widgets, sounds and callbacks away with them; the input
  device's hooks into the debug window hold it weakly.
- Threads: the sound callback reads a shared buffer that nobody writes any more; the effects hand a finished list to the render thread.
- Buttons never take the keyboard, so `Space` cannot press the last one again.
- The material generators, the scripts, and the numbers of tests in `FIRST-RUN.md` (68).
