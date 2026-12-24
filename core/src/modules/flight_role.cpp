// WP-PERF-1: see PartModule::Role (ksp/modules/part_module.hpp). C++ only; the classes are the C#'s own (`module is T`).
#include "ksp/aero/lifting_surface.hpp"
#include "ksp/fineprint/sentinel.hpp"
#include "ksp/modules/lighting_modules.hpp"
#include "ksp/modules/misc_modules.hpp"
#include "ksp/modules/module_command.hpp"
#include "ksp/modules/module_docking_node.hpp"
#include "ksp/modules/module_engines.hpp"
#include "ksp/modules/module_gimbal.hpp"
#include "ksp/modules/module_grapple_node.hpp"
#include "ksp/modules/module_rcs.hpp"
#include "ksp/modules/module_reaction_wheel.hpp"
#include "ksp/modules/module_resource_intake.hpp"
#include "ksp/modules/overheat_display.hpp"
#include "ksp/modules/part_module.hpp"
#include "ksp/modules/resource_processing.hpp"
#include "ksp/modules/science_modules.hpp"
#include "ksp/serenity/base_servo.hpp"
#include "ksp/thermal/thermal_modules.hpp"

namespace ksp {

FlightRole ClassifyFlightRole(PartModule& module) {
    PartModule* m = &module;
    if (dynamic_cast<ModuleEngines*>(m) != nullptr) return FlightRole::Engines;
    if (dynamic_cast<ModuleRCS*>(m) != nullptr) return FlightRole::RCS;
    if (dynamic_cast<ModuleControlSurface*>(m) != nullptr) return FlightRole::ControlSurface;
    if (dynamic_cast<ModuleLiftingSurface*>(m) != nullptr) return FlightRole::LiftingSurface;
    if (dynamic_cast<ModuleResourceIntake*>(m) != nullptr) return FlightRole::Intake;
    if (dynamic_cast<ModuleCommand*>(m) != nullptr) return FlightRole::Command;
    if (dynamic_cast<ModuleSAS*>(m) != nullptr) return FlightRole::SAS;
    if (dynamic_cast<ModuleGimbal*>(m) != nullptr) return FlightRole::Gimbal;
    if (dynamic_cast<ModuleReactionWheel*>(m) != nullptr) return FlightRole::ReactionWheel;
    if (dynamic_cast<Expansions::Serenity::BaseServo*>(m) != nullptr) return FlightRole::Servo;
    if (dynamic_cast<ModuleDockingNode*>(m) != nullptr) return FlightRole::DockingNode;
    if (dynamic_cast<ModuleGrappleNode*>(m) != nullptr) return FlightRole::GrappleNode;
    if (dynamic_cast<ModuleGenerator*>(m) != nullptr) return FlightRole::Generator;
    if (dynamic_cast<ModuleAlternator*>(m) != nullptr) return FlightRole::Alternator;
    if (dynamic_cast<BaseConverter*>(m) != nullptr) return FlightRole::Converter;
    if (dynamic_cast<ModuleAblator*>(m) != nullptr) return FlightRole::Ablator;
    if (dynamic_cast<ModuleLight*>(m) != nullptr) return FlightRole::Light;
    if (dynamic_cast<ModuleColorChanger*>(m) != nullptr) return FlightRole::ColorChanger;
    if (dynamic_cast<ModuleActiveRadiator*>(m) != nullptr) return FlightRole::ActiveRadiator;
    if (dynamic_cast<ModuleCoreHeat*>(m) != nullptr) return FlightRole::CoreHeat;
    if (dynamic_cast<ModuleConductionMultiplier*>(m) != nullptr) return FlightRole::ConductionMultiplier;
    if (dynamic_cast<ModuleEnviroSensor*>(m) != nullptr) return FlightRole::EnviroSensor;
    if (dynamic_cast<ModuleResourceDrain*>(m) != nullptr) return FlightRole::ResourceDrain;
    if (dynamic_cast<ModuleBiomeScanner*>(m) != nullptr) return FlightRole::BiomeScanner;
    if (dynamic_cast<SentinelMission::SentinelModule*>(m) != nullptr) return FlightRole::Sentinel;
    if (dynamic_cast<MultiModeEngine*>(m) != nullptr) return FlightRole::MultiModeEngine;
    if (dynamic_cast<ModuleScienceExperiment*>(m) != nullptr) return FlightRole::ScienceExperiment;
    if (dynamic_cast<ModuleResourceScanner*>(m) != nullptr) return FlightRole::ResourceScanner;
    if (dynamic_cast<ModuleOrbitalSurveyor*>(m) != nullptr) return FlightRole::OrbitalSurveyor;
    if (dynamic_cast<ModuleGPS*>(m) != nullptr) return FlightRole::GPS;
    if (dynamic_cast<ModuleSpaceObjectInfoBase*>(m) != nullptr) return FlightRole::SpaceObjectInfo;
    if (dynamic_cast<ModuleAnalysisResource*>(m) != nullptr) return FlightRole::AnalysisResource;
    if (dynamic_cast<ModuleOverheatDisplay*>(m) != nullptr) return FlightRole::OverheatDisplay;
    return FlightRole::None;
}

}  // namespace ksp
