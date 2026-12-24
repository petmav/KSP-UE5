# WP-FIX-23 progress

- Done: `dotnet/safe_file.{hpp,cpp}`, `WriteAllBytes` through it, backup/mission copies, `KSPUtil::MoveFile`, damaged-save refusal, SAVE_BACKUPS wired, failed craft saves reported.
- Done: `tests/test_safe_save.cpp`, `tests/safe_save_kill.cpp` (ctest `safe_save.kill`), damaged quicksave in `capi/capi_host.c`, README row.
- To do: build, run tests, in-place negative control, measure (`safe_save_kill --bench`), STATUS section, full gates, PR.
