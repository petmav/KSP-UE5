---
name: wp49b-audio-lessons
description: WP-49b audio port - script-trace gate pattern, committed-diff nature of pr_review std:: check, header/compile traps
metadata:
  type: project
---

- Gate for state machines with no golden data: a tiny C++ trace exe plus a Python reference written from the C# (generators for Unity coroutines) over one script; passed first run.
- `pr_review.py` flags any `std::` maths, exact ones too (`fmod`, `floor`, `atan2`): mark `// std-math-ok` or use `ksp::dotnet`. Run it before the long queued run, not only inside combo.
- Before queueing a build, `g++ -std=c++20 -fsyntax-only` in WSL over new files (script file, `MSYS_NO_PATHCONV=1 wsl bash <path>`); a queue turn costs minutes.
- `StockPQSCities()` is in `ksp/space_center/pqs_city.hpp`; `repositionRadial` is a `std::array<float,3>`.
