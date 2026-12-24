// WP-28c: the part modules of the FixedUpdate stage that push nothing: generators, alternators, resource converters and drills, ablators, active
// radiators, core heat, conduction multipliers, sensors, the drain valve, the biome scanner; and the frame-rate messages (Unity's Update and
// Part.ModulesOnUpdate) of the modules no other host calls. PartModuleForces (part_forces.hpp) calls both from its loops over the loaded vessels'
// parts, so a module runs where KSP runs it: after the modules before it on its part and before those behind it. A vessel that is not loaded runs
// none of them (as in the C#); a converter catches up with its `lastUpdateTime` once its vessel is loaded (BaseConverter.GetDeltaTime).
//
// core/tools/wp28c/module_ticks.py (ctest tools.wp28c_module_ticks) holds the list of all stock modules with a tick and who calls them.
#pragma once

#include "ksp/modules/part_module.hpp"

namespace ksp {
class Part;
}

namespace ksp::physics {

// FlightRole is ordered for these two (part_module.hpp): a module of any other class costs one comparison
constexpr bool ProcessesOnFixedUpdate(FlightRole r) { return r >= FlightRole::Generator && r <= FlightRole::Sentinel; }
constexpr bool ProcessesOnUpdate(FlightRole r) { return r >= FlightRole::Converter; }

// Unity's FixedUpdate message of `m` on `part` (its Start message before the first one). An exception ends the message, not the step, as in Unity.
void ProcessingFixedUpdate(Part& part, PartModule& m);
// Unity's Update message, or PartModule.OnUpdate from Part.Update (Part.cs:4337 -> :5751: a started part, FlightGlobals.ready, an enabled module)
void ProcessingUpdate(Part& part, PartModule& m);
// WP-48a: FixedUpdate (and ColorChanger's Update) of one editor part's light and colour modules
void LightingEditorTick(Part& part);

}  // namespace ksp::physics
