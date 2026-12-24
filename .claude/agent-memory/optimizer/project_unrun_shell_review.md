---
name: unrun-shell-review
description: UE-REVIEW (2026-12-24) - fault classes found by reading ~14,000 lines of Unreal shell code that had never run, and where the engine decides
metadata:
  type: project
---

- Tests and `-KspKeys` press keys behind Slate, so nobody saw that Unreal's own debug bindings (`BaseInput.ini`, `DebugExecBindings`) act on KSP's keys in `-game`: F5 = shader complexity view, F9 = screenshot, F11 = full screen. Cleared in `Config/DefaultInput.ini`.
- An `IInputProcessor` sees keys before every text field: ask for the focused widget type and for `ViewportConsole->ConsoleActive()`.
- While core's frames are held nobody takes the input frame: everything pressed in a menu arrives in the first frame of the next scene. Forget it, do not release it.
- Core answers 0 with `kspcore_last_error`; the shell logged it and showed nothing. For every call ask: what is on the screen after a refusal?
- Panels that are rebuilt when a value changes lose clicks (between press and release), scroll position and keyboard focus.

**Why:** all of these compile, pass unit gates, and show up only with a person at the keyboard.
**How to apply:** when shell code cannot be run, walk through these five questions per screen. The findings are in `ue5/REVIEW-FIRST-RUN.md`. See [[unreal-integration]].
