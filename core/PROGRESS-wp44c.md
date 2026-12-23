# WP-44c progress (tracking station of our own design, core side)

- [x] view-model and text table: core/include/ksp/ui/tracking_station.hpp, core/src/ui/tracking_station.cpp
- [x] scene: core/src/host/tracking_station_host.{hpp,cpp}; a few calls in game_host.cpp
- [x] C ABI: core/include/kspcore/kspcore_tracking.h (commands 150-163), core/src/capi/kspcore_tracking.cpp
- [x] orbit lines in the scene (hud_host.cpp, kspcore_view.cpp)
- [x] ctest capi.tracking_station + capi.tracking_station_reference (tools/wp44c/)
- [x] fix found on the way: a flight's save dropped career SCENARIO data (modules/scenario_runner.cpp CarryOver)
- [x] STATUS.md, README, progress.csv
- [x] merged main 15d0d4f4; full checklist passed; PR
