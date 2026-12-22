# WP-UE-10, second half, core side: progress (model state per loaded part)

Branch `wpue10b`, from `da284d4b` (= the tree of main `6d0fecde`, merged). Results and numbers: `STATUS.md` "WP-UE-10, second half, core side".

## Steps

- [x] Baseline of the flight slice, the Kerbal X log and the part rig test, taken from binaries built at `da284d4b`.
- [x] `PartModel` / `PartModelPrototype` (`include/ksp/parts/part_model.hpp`): one `mu::PartModelRig` copy per loaded part, its `Animation`
      components, transforms that were re-parented or detached, and `Changes()` (the nodes that differ from the prefab).
- [x] `PartModelHost` (`include/ksp/host/part_model_host.hpp`): the transform seams of the modules answered from the part's model; the Unity
      messages of the model modules nothing else ran.
- [x] `WheelPhysicsHost` installed in the flight scene on the same rigs (`liveRig`, `liveAnimation`, `startWithParts`).
- [x] Snapshot: `nodes` filled, `kspcore_node_pose.node`, `kspcore_node_detail`, `kspcore_node_details`. ABI version 2, old offsets unchanged.
- [x] Reference `tools/wpue10/model_state_reference.py`, unit gate `tests/test_part_model_host.cpp`, C gate `tests/capi/capi_model_state.c`.
- [x] Lookup failures examined (see STATUS).
- [x] Frame cost measured, one hot spot removed (`PartModule::AsWheelBase`).
- [x] Merged `wpue04b` (#70) and main `c2b0dd41`; fresh suite 63 / 63, random orders 11 and 27, GCC syntax check, `pr_review.py` (STATUS "Verification").
- [ ] Shell side: not this package (`ue5/` belongs to another one). The exact steps are in STATUS "What the shell has to do".

## Things that cost time

- `ctest --test-dir core/build` finds no test: the tree is `core/build/RelWithDebInfo` (Windows preset).
- `kspcore_node_pose` has 4 bytes of tail padding on 64-bit targets. The node index went there, so an old shell reads the same bytes.
- A look-at module can move the target of a pair it handled before (gear links). The end state therefore does not satisfy "every mover points at
  its target"; the reference runs the same sequence in float64 instead.
- `turboJet.mu` has rotation curves without keys. Evaluated, they give a zero quaternion; they are skipped now (UNVERIFIED native behaviour).
- The reduced `.mu` files of `tests/data/mucollider` keep no material animations: `FXModuleAnimateThrottle` cannot find its clips on the mirror.
- A timing against an old base mixes in everything merged since: the final comparison needed a build of main itself (`git archive` to a temp folder).
- Asking every part `dynamic_cast<ModuleWheelBase*>` per module, twice a frame, was the largest cost of the first version.
