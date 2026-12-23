// WP-UE-02: Part.FixedUpdate in the flight scene (Part.cs:4092, the branch from :4153 on). C# paths are relative to
// decompiled/KSP-Decompiled/Assembly-CSharp/. PartModuleForces::FixedUpdateVessel (src/physics/part_forces.cpp) calls it for every
// loaded part before the part's own modules, the measured script order (run1-L_calltrace.csv seq 22-276, FlightIntegrator is 278): the
// mass set here is the one FlightIntegrator.UpdateMassStats turns into rb.mass and the thermal mass in the same tick.
#include <string>

#include "ksp/career/format.hpp"
#include "ksp/core/cheat_options.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/orbit/time_warp.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/unity/random.hpp"
#include "ksp/vessel/vessel.hpp"
#include "ksp/vessel/vessel_types.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/space_center/scene_drivers.hpp"

namespace ksp {

// Part.cs:4092. Not here: the editor branch (:4100-4151, the CrewAssignmentDialog's manifest), ValidateInertiaTensor (:4159:
// VesselPhysics keeps the tensors), CompoundPart.onPartFixedUpdate (:4160: VesselPhysics::Cut drops the struts between pieces),
// InternalFixedUpdate (:4165, the IVA model) and HeatGaugeUpdate. The temperature / pressure / g limits (:4194-4210) are CheckPartLimits.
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

// The three checks Part.FixedUpdate calls after HeatGaugeUpdate (WP-58a; Part.cs:4194-4265). The draws from UnityEngine.Random happen only past a limit, as the && chains make them in the C#.
bool Part::CheckPartLimits() {
    if (FlightDriver::Pause() || state_ == PartStates::DEAD || state_ == PartStates::PLACEMENT || state_ == PartStates::CARGO ||
        HighLogic::LoadedScene() != GameScenes::FLIGHT || !fields.started)
        return false;
    const float dt = TimeWarp::fixedDeltaTime();
    Vessel* const v = vessel;
    const std::string title = partInfo != nullptr ? partInfo->title : std::string();
    // Part.cs:4213 _CheckPartTemp
    if ((fields.temperature > fields.maxTemp || fields.skinTemperature > fields.skinMaxTemp) && !CheatOptions::IgnoreMaxTemperature) {
        const double num = dotnet::Math::Max(fields.temperature / fields.maxTemp, fields.skinTemperature / fields.skinMaxTemp);
        if (static_cast<double>(UnityRandom::Global().Range(0.0f, 1.0f)) <= fx(fields.tempExplodeChance) * fx(dt) * num) {
            const std::string k = KSP::Localization::Localizer::Format("#autoLOC_7001406");
            const std::string msg = fields.temperature > fields.maxTemp
                ? dotnet::FormatDoubleF(fields.temperature, 0) + " / " + dotnet::FormatDoubleF(fields.maxTemp, 0) + k
                : dotnet::FormatDoubleF(fields.skinTemperature, 0) + " / " + dotnet::FormatDoubleF(fields.skinMaxTemp, 0) + k;
            EventReport report(FlightEvents::OVERHEAT, this, title, "", 0, msg, fields.explosionPotential);
            events::GameEvents::onOverheat.Fire(&report);
            explodeOverheat = true;
            return true;
        }
    }
    Game* const game = HighLogic::CurrentGame();
    if (game == nullptr || game->Parameters == nullptr || v == nullptr) return false;
    // Part.cs:4228 _CheckPartPressure
    double num = fields.staticPressureAtm * 101.325 + fields.dynamicPressurekPa;
    if (!ShieldedFromAirstream() && num > fields.maxPressure * Vessel::warningThresholdPres &&
        game->Parameters->CustomParams<GameParameters::AdvancedParams>().PressurePartLimits) {
        const double num2 = num / fields.maxPressure;
        if (num2 > v->partMaxPresThresh) v->partMaxPresThresh = num2;
        if (!CheatOptions::NoCrashDamage && num > fields.maxPressure &&
            static_cast<double>(UnityRandom::Global().Range(0.0f, 1.0f)) <= fx(fields.presExplodeChance) * fx(dt) * num2) {
            EventReport report(FlightEvents::OVERPRESSURE, this, title, "", 0,
                               KSP::Localization::Localizer::Format("#autoLOC_207654", {career::FormatNumber(num, "N0") + " / " +
                                                                                        career::FormatNumber(fields.maxPressure, "N0")}),
                               fields.explosionPotential);
            events::GameEvents::onOverPressure.Fire(&report);
            return true;
        }
    }
    // Part.cs:4246 _CheckPartG
    if (v->geeForce > fields.gTolerance * Vessel::warningThresholdG &&
        game->Parameters->CustomParams<GameParameters::AdvancedParams>().GPartLimits) {
        num = v->geeForce / fields.gTolerance;
        if (num > v->partMaxGThresh) v->partMaxGThresh = num;
        if (!CheatOptions::NoCrashDamage && v->geeForce > fields.gTolerance &&
            static_cast<double>(UnityRandom::Global().Range(0.0f, 1.0f)) <= fx(fields.gExplodeChance) * fx(dt) * num) {
            EventReport report(FlightEvents::OVERG, this, title, "", 0,
                               dotnet::FormatDoubleF(v->geeForce, 0) + " / " + dotnet::FormatDoubleF(fields.gTolerance, 0) + " G",
                               fields.explosionPotential);
            events::GameEvents::onOverG.Fire(&report);
            return true;
        }
    }
    return false;
}

}  // namespace ksp
