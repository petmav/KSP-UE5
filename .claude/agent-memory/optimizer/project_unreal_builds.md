---
name: unreal-builds
description: Traps of building and testing the Unreal project on this PC - stale core library in the bridge, compiles that look hung, build and test order, sprites cut by Unity
metadata:
  type: project
---

- **"Target is up to date" with a new `kspcore.lib`:** the source engine's UBT treats every external library as an import library and never relinks for it. Fixed on
  2026-12-30 in `KspCoreBridge.Build.cs` (library time as a definition). When Unreal shows none of a core change, compare the times of `kspcore.lib` and
  `UnrealEditor-KspCoreBridge.dll` first.
- **A `cl.exe` with 4 s of CPU after 8 minutes was not hung.** The engine lies on a hard disk (E:); after a core build or other agents' work the file cache is cold and one file
  takes 5 to 8 minutes. Look at the disk load of E: before stopping anything; a stopped build starts from the cold cache again.
- Build and test one after the other in ONE background command; do not edit `ue5/Source` while a build runs (an object made from the old text gets the newer time).
- **Since the reset of 2026-12-30 16:47 every heavy run takes a PC-wide turn** (`core/tools/heavy_run.ps1`, called by all scripts); run Unreal's tests in groups joined with `+`,
  save `automation.log` after each (it is overwritten). A run that a reset cut off still counts up to its last "Test Completed" line if the build stays the same.
- `touch` on the library to test relinking: put the old time back (`touch -r`), or 90 core test programs link again.

**Interface pictures:** `ui/flight_hud.json` gives each sprite's full cell (`rect`) and the part left after Unity's trimming (`textureRect`, `textureRectOffset`, from the bottom). Pictures that
take turns (lit / dark) are trimmed differently: draw them in the cell (`SKspSprite ... WholeCell(true)`). What covers what in KSP: `ue5/Tools/print_canvas_order.py`.

**Why:** each of these cost between 10 minutes and an hour on 2026-12-30.
**How to apply:** at the start of any package that changes core and is then checked in Unreal. See [[unreal-integration]], [[unreal-kerbals]].
