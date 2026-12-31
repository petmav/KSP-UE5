# WP-33d progress: EVA construction with the mouse

- [x] Part.OnAttachFlight / OnDetachFlight (src/parts/part_construction.cpp), wired into the EVA construction editor
- [x] src/host/construction_host.cpp and include/kspcore/kspcore_construction.h
- [x] hosted test tests/capi/capi_construction_mouse.c (landed and orbit), unit test of attach / detach updated
- [x] sanitizer run (core/build/asan), unit shards and random orders, lifetime, hook list
- [x] docs, merge of main
- [x] final run after the merge (state hashes unchanged), PR
- [x] CI capi.inventory crash: dangling grid pointer (InventoryGridRef); ASan clean on the three hosted inventory tests
