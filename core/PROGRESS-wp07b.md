# WP-07b progress (maneuver tool)

- [x] spec read; dead code listed in include/ksp/orbit/transfer_math.hpp
- [x] core: orbit/transfer_math, orbit/transfer_search (coroutines), ui/maneuver_tool, host/transfer_host, kspcore_transfer.h (commands 340-347)
- [x] first build green
- [x] tests/test_transfer.cpp, tools/wp07b/transfer_reference.py, tests/capi/capi_transfer.c (ctest transfer, transfer.reference, capi.transfer) - being made green
- [ ] merge main, full gates, STATUS.md, progress.csv, OPEN-WORK item 16, PR

Scripts (session scratchpad): wp07b_bt.sh = build + the three tests, run through load_turn.sh.
