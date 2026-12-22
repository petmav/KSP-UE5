// WP-UE-02: Part.FixedUpdate in the flight scene (Part.cs:4092, the branch from :4153 on). C# paths are relative to
// decompiled/KSP-Decompiled/Assembly-CSharp/. PartModuleForces::FixedUpdateVessel (src/physics/part_forces.cpp) calls it for every
// loaded part before the part's own modules, the measured script order (run1-L_calltrace.csv seq 22-276, FlightIntegrator is 278): the
// mass set here is the one FlightIntegrator.UpdateMassStats turns into rb.mass and the thermal mass in the same tick.
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/space_center/scene_drivers.hpp"

namespace ksp {

// Part.cs:4092. Not here: the editor branch (:4100-4151, the CrewAssignmentDialog's manifest), ValidateInertiaTensor (:4159:
// VesselPhysics keeps the tensors), CompoundPart.onPartFixedUpdate (:4160: VesselPhysics::Cut drops the struts between pieces),
// InternalFixedUpdate (:4165, the IVA model), HeatGaugeUpdate and the CheckPartTemp / Pressure / G limits (:4194-4210).
void Part::FixedUpdate() {
    kerbalMass = 0.0f;
    kerbalInventoryMass = 0.0f;
    kerbalResourceMass = 0.0f;
    if (FlightDriver::Pause() || state_ == PartStates::DEAD || state_ == PartStates::PLACEMENT || state_ == PartStates::CARGO ||
        HighLogic::LoadedScene() != GameScenes::FLIGHT || !fields.started)
        return;
    if (state_ == PartStates::ACTIVE) ModulesOnFixedUpdateMass();
    else UpdateMass();
    const bool kerbalEVA = !protoModuleCrew.empty() && isKerbalEVA();
    if (!kerbalEVA) {
        kerbalMass = f32store(fx(static_cast<float>(protoModuleCrew.size())) * fx(PhysicsGlobals::KerbalCrewMass()));
        fields.mass = f32store(fx(fields.mass) + fx(kerbalMass));
    }
    for (size_t k = 0; k < protoModuleCrew.size(); k++) {
        protoModuleCrew[k]->ActiveFixedUpdate(*this);
        if (!kerbalEVA) {
            const float num3 = protoModuleCrew[k]->ResourceMass();
            fields.mass = f32store(fx(fields.mass) + fx(num3));
            kerbalResourceMass = f32store(fx(kerbalResourceMass) + fx(num3));
            const float num2 = protoModuleCrew[k]->InventoryMass();
            fields.mass = f32store(fx(fields.mass) + fx(num2));
            // :4189 adds to inventoryMass, not to kerbalInventoryMass (which stays 0 in flight). UpdateMass clears it every tick, the ACTIVE
            // branch does not: on an ACTIVE part it grows by the crew's inventory mass every tick, as in the game (nothing but the debug
            // screen ScreenVesselMassPartInfo.cs:51 reads it).
            inventoryMass = f32store(fx(inventoryMass) + fx(num2));
        }
    }
}

}  // namespace ksp
