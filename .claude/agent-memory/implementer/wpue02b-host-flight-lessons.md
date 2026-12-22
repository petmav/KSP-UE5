---
name: wpue02b-host-flight-lessons
description: game-host gotchas found by a pure-C flight test (crew, struts, teardown, g++ includes)
metadata:
  type: project
---

- A pure-C ctest must end with kspcore_game_shutdown and set stdout unbuffered; otherwise a teardown segfault eats all output.
- A second launch in one game seats different kerbals (maybe no pilot, so no SAS); start a new game per case.
- The hosted flight runs only what the host or StartVesselInFlight calls: check Part.Start tail calls (onStartComplete, RegisterCrew) when a module seems dead.
- MSVC PCH hid a missing localizer include in game_host.cpp; WSL g++ -fsyntax-only needs -I for tools/support dirs and dummy KSPCORE_*_DIR defines.
- C# cite checker reads the next Class::Name line; for renamed functions start the comment with "// C# File.cs:N".
