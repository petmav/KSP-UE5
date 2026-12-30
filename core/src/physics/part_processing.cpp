// WP-28c: see ksp/physics/part_processing.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include "ksp/physics/part_processing.hpp"

#include <exception>
#include <string>

#include "ksp/celestial/flight_globals.hpp"
#include "ksp/core/log.hpp"
#include "ksp/fineprint/sentinel.hpp"
#include "ksp/modules/lighting_modules.hpp"
#include "ksp/modules/misc_modules.hpp"
#include "ksp/modules/module_engines.hpp"
#include "ksp/modules/overheat_display.hpp"
#include "ksp/modules/resource_processing.hpp"
#include "ksp/modules/science_modules.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/part_forces.hpp"
#include "ksp/thermal/thermal_modules.hpp"

namespace ksp::physics {
namespace {

// Unity logs an exception of a message and goes on with the next component. The same module throws again on every step: logged once.
template <class F>
void Message(Part& part, PartModule& m, const char* what, F&& f) {
    try {
        f();
    } catch (const std::exception& e) {
        if (!m.unityMessageFailed) log::Error("[PartModules]: " + m.moduleName + "." + what + " on " + part.gameObjectName + ": " + e.what());
        m.unityMessageFailed = true;
    }
}

// Unity sends Start once, before a component's first Update or FixedUpdate and after Part.Start (which runs the modules' OnStart)
void Start(PartModule& m) {
    if (m.unityStarted) return;
    m.unityStarted = true;
    switch (m.Role()) {
        case FlightRole::Ablator: {  // ModuleAblator.cs:106
            auto& a = static_cast<ModuleAblator&>(m);
            Part& p = *a.PartOf();
            // :108-113: charModule = part.Modules.GetScalarModule(charModuleName)
            a.charModule = p.Modules().GetScalarModule(a.Get<std::string>("charModuleName"));
            a.charModuleFound = a.charModule != nullptr;
            a.Start();
            break;
        }
        case FlightRole::ColorChanger: static_cast<ModuleColorChanger&>(m).Start(); break;  // ModuleColorChanger.cs:289
        case FlightRole::ActiveRadiator: static_cast<ModuleActiveRadiator&>(m).Start(); break;              // ModuleActiveRadiator.cs:152
        case FlightRole::CoreHeat: static_cast<ModuleCoreHeat&>(m).Start(); break;                          // ModuleCoreHeat.cs:161
        case FlightRole::ConductionMultiplier: static_cast<ModuleConductionMultiplier&>(m).Start(); break;  // ModuleConductionMultiplier.cs:19
        default: break;
    }
}

// ModuleResourceDrain.cs:495: base.part.AddForce(base.part.transform.forward * perResourceThrust), one per resource it lets out
void DrainFixedUpdate(Part& part, ModuleResourceDrain& d) {
    if (!d.enabledBehaviour) return;
    d.addedForces.clear();
    d.FixedUpdate();
    for (const float thrust : d.addedForces) PartAddForce(part, Vector3d(part.partTransform.forward() * thrust));
}

}  // namespace

void ProcessingFixedUpdate(Part& part, PartModule& m) {
    Message(part, m, "FixedUpdate", [&] {
        Start(m);
        switch (m.Role()) {
            case FlightRole::Generator: static_cast<ModuleGenerator&>(m).FixedUpdate(); break;    // ModuleGenerator.cs:147
            case FlightRole::Alternator: static_cast<ModuleAlternator&>(m).FixedUpdate(); break;  // ModuleAlternator.cs:110
            case FlightRole::EnviroSensor: static_cast<ModuleEnviroSensor&>(m).FixedUpdate(); break;  // ModuleEnviroSensor.cs:97
            case FlightRole::ResourceDrain: DrainFixedUpdate(part, static_cast<ModuleResourceDrain&>(m)); break;  // ModuleResourceDrain.cs:156
            case FlightRole::BiomeScanner: static_cast<ModuleBiomeScanner&>(m).FixedUpdate(); break;  // ModuleBiomeScanner.cs:28
            case FlightRole::ActiveRadiator: static_cast<ModuleActiveRadiator&>(m).FixedUpdate(); break;  // ModuleActiveRadiator.cs:216
            case FlightRole::CoreHeat: static_cast<ModuleCoreHeat&>(m).FixedUpdate(); break;              // ModuleCoreHeat.cs:273
            case FlightRole::ConductionMultiplier: static_cast<ModuleConductionMultiplier&>(m).FixedUpdate(); break;  // ModuleConductionMultiplier.cs:24
            case FlightRole::Sentinel: static_cast<SentinelMission::SentinelModule&>(m).FixedUpdate(); break;  // SentinelMission/SentinelModule.cs:63
            case FlightRole::Converter: static_cast<BaseConverter&>(m).FixedUpdate(); break;  // BaseConverter.cs:500: converters, drills, the science lab's
            case FlightRole::Ablator: static_cast<ModuleAblator&>(m).FixedUpdate(); break;    // ModuleAblator.cs:166
            case FlightRole::Light: static_cast<ModuleLight&>(m).FixedUpdate(); break;         // ModuleLight.cs:989
            case FlightRole::ColorChanger: static_cast<ModuleColorChanger&>(m).FixedUpdate(); break;  // ModuleColorChanger.cs:298
            default: break;
        }
    });
}

void ProcessingUpdate(Part& part, PartModule& m) {
    const bool onUpdate = part.fields.started && FlightGlobals::ready && m.isEnabled;
    Message(part, m, "Update", [&] {
        Start(m);
        switch (m.Role()) {
            case FlightRole::Converter:
                if (onUpdate) static_cast<BaseConverter&>(m).OnUpdate();  // the asteroid and comet drills (ModuleAsteroidDrill.cs:205)
                break;
            case FlightRole::Ablator: static_cast<ModuleAblator&>(m).Update(); break;  // ModuleAblator.cs:223
            case FlightRole::ColorChanger: static_cast<ModuleColorChanger&>(m).Update(); break;  // ModuleColorChanger.cs:328
            case FlightRole::MultiModeEngine:
                if (onUpdate) static_cast<MultiModeEngine&>(m).OnUpdate();  // MultiModeEngine.cs:380
                break;
            case FlightRole::ScienceExperiment: static_cast<ModuleScienceExperiment&>(m).Update(); break;  // ModuleScienceExperiment.cs:303
            case FlightRole::ResourceScanner: static_cast<ModuleResourceScanner&>(m).Update(); break;      // ModuleResourceScanner.cs:101
            case FlightRole::OrbitalSurveyor: static_cast<ModuleOrbitalSurveyor&>(m).Update(); break;      // ModuleOrbitalSurveyor.cs:128
            case FlightRole::GPS: static_cast<ModuleGPS&>(m).Update(); break;                              // ModuleGPS.cs:85
            case FlightRole::SpaceObjectInfo: static_cast<ModuleSpaceObjectInfoBase&>(m).Update(); break;  // ModuleAsteroidInfo.cs:36, ModuleCometInfo.cs:36
            case FlightRole::AnalysisResource: static_cast<ModuleAnalysisResource&>(m).Update(); break;    // ModuleAnalysisResource.cs:23
            case FlightRole::OverheatDisplay:
                if (onUpdate) static_cast<ModuleOverheatDisplay&>(m).OnUpdate();  // ModuleOverheatDisplay.cs:34
                break;
            default: break;
        }
    });
}

// The editor has no physics step for its parts: the light and colour modules get their messages from the editor's host
void LightingEditorTick(Part& part) {
    for (size_t i = 0; i < part.Modules().Count(); ++i) {
        PartModule& m = *part.Modules().GetModule(i);
        const FlightRole role = m.Role();
        if (role != FlightRole::Light && role != FlightRole::ColorChanger) continue;
        ProcessingFixedUpdate(part, m);
        if (role == FlightRole::ColorChanger) ProcessingUpdate(part, m);
    }
}

}  // namespace ksp::physics
