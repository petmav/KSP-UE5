# WP-33b progress: inventories and EVA construction in the hosted game (core)

- 2026-12-24: kspcore_inventory.h, src/host/inventory_host.{hpp,cpp}, src/capi/kspcore_inventory.cpp, GameHost::Inventory, EditorHost::ShipParts.
- Gate: tests/capi/capi_inventory.c against tools/wp33b/check_inventory.py (ctest capi.inventory).
- Gate passes (226 records + 6 construction values, 0 differences); origin/main merged; full gates running.
