# WP-54d progress

- [x] specs read; prebuilt_spawn PRELAUNCH + shared placement; mission_system; Fire scene branch; SwitchActiveVessel
- [x] build (ci-vs-select merged)
- [x] Python reference + tests (11 cases pass), STATUS, README, progress.csv
- [x] checklist (fresh suite, rs 11 / 27, WSL syntax, pr_review)
- [x] PR

## Follow-up: tests for the ported-but-not-run parts

- tests/test_mission_setup.cpp (12 cases) + tests/mission_world54d.hpp; ref54d.py gained orbit, landed, flight, craftCopy, checkpoint.
- Fixed: CreateNewGame missions/ prefix, SimpleMission HasSave, analytics HasSave.
- Merged origin/main (#84, then #86 #88 #89). Fresh suite 72/72, rs 11 and 27 1,225 cases pass, parity hash 2c4ae66445a41c81. Pushed.
