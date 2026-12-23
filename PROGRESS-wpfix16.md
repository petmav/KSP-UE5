# WP-FIX-16: memory faults in the core, searched with AddressSanitizer

Branch `wpfix16`, worktree `D:/Projects/wt-wpfix16`, base int12 (`66d1f2e0`).

## 2026-12-24
- Tools: WSL Ubuntu 24.04 has clang 18 and gcc 13 with their sanitizer runtimes; nothing had to be installed.
- Preset `linux-asan` (clang, address + undefined, `-O1`), only cache variables: the other presets and the CMake lists are untouched.
