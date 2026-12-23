# WP-33c progress (branch wp33c, on int13 463fbf5b)

- [x] 1. Held part with no free slot: swaps undone, then any slot (inventory_host.cpp `ReturnHeld`); editor save and launch return it first.
- [x] 2. Ladder pointer of a kerbal when the part is destroyed in flight (`Part::onDestroyed`, `KerbalEVA::PartDestroyed`). Not fixed on wpfix16 or wpfix14.
- [x] 3. Overlap count of a ground part's ghost (`InventoryHost::Overlaps`, `PhysicsWorld::OverlapShapeShapes`).
- [ ] 4. Building with the mouse: not done. See STATUS "WP-33c".
- [x] 5. Hosted repair test: `capi.inventory_full`, 68 records, 0 differences.
- [x] Ladder case red without the fix; new flights and unit cases 20 of 20.
- [x] combo.sh (ctest 128/128, rs 11 and 27, pr_review), hashes unmoved. Push and PR.
- [x] Follow-up: one part leaves a stack, retrieval guard, settling mass; red before, final gate, new PR.
