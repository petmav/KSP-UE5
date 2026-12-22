// WP-PERF-1: see PartModule::Role (ksp/modules/part_module.hpp). C++ only; the classes are the C#'s own (`module is T`).
#include "ksp/aero/lifting_surface.hpp"
#include "ksp/modules/module_command.hpp"
#include "ksp/modules/module_docking_node.hpp"
#include "ksp/modules/module_engines.hpp"
#include "ksp/modules/module_gimbal.hpp"
#include "ksp/modules/module_grapple_node.hpp"
#include "ksp/modules/module_rcs.hpp"
#include "ksp/modules/module_reaction_wheel.hpp"
#include "ksp/modules/module_resource_intake.hpp"
#include "ksp/modules/part_module.hpp"
#include "ksp/serenity/base_servo.hpp"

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
    return FlightRole::None;
}

}  // namespace ksp
