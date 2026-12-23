---
name: wpue18a-scripted-flight-lessons
description: scripted-pilot flight tests and Unreal builds on this PC (map view locks, module-by-module build, Build.bat lock)
metadata:
  type: project
---

- Map view's input lock holds staging, attitude and SAS (matches the C#): a scripted pilot must leave the map to fly.
- `build.ps1` for the whole editor target stops with FailedDueToEngineChange; `-Module <name>` for the five project modules works (never -AllowEngineChanges).
- UnrealEditor-Cmd sits idle at TurnkeySupport while another worktree's UBT holds the Build.bat lock; with several agents an Unreal run can take 30 min or more.
