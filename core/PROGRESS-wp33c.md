# WP-33c progress (branch wp33c, on int13 463fbf5b)

- [x] 1. Held part with no free slot: swaps undone, then any slot (inventory_host.cpp `ReturnHeld`); editor save and launch return it first.
- [x] 2. Ladder pointer of a kerbal when the part is destroyed in flight (`Part::onDestroyed`, `KerbalEVA::PartDestroyed`). Not fixed on wpfix16 or wpfix14.
- [x] 3. Overlap count of a ground part's ghost (`InventoryHost::Overlaps`, `PhysicsWorld::OverlapShapeShapes`).
- [ ] 4. Building with the mouse: not done. See STATUS "WP-33c".
- [ ] 5. Hosted repair test: written (`capi.inventory_full`), not yet run.
- [ ] Build, tests, red-before run of the ladder test, 20 runs of the new flights, combo.sh, STATUS, PR.
