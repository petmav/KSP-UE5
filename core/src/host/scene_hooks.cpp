// WP-FIX-20. See scene_hooks.hpp.
#include "scene_hooks.hpp"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ksp/career/career_environment.hpp"
#include "ksp/career/format.hpp"
#include "ksp/career/funding.hpp"
#include "ksp/career/progress.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/commnet/comm_net_vessel.hpp"
#include "ksp/commnet/commnet_scene.hpp"
#include "ksp/contracts/contract_environment.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/fineprint/utilities.hpp"
#include "ksp/input/flight_input_handler.hpp"
#include "ksp/inventory/inventory.hpp"
#include "ksp/kerbals/kerbal_misc.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/modules/animation_modules.hpp"
#include "ksp/modules/deployables.hpp"
#include "ksp/modules/module_command.hpp"
#include "ksp/modules/module_data_transmitter.hpp"
#include "ksp/modules/module_docking_node.hpp"
#include "ksp/modules/parachutes.hpp"
#include "ksp/modules/resource_modules.hpp"
#include "ksp/modules/science_modules.hpp"
#include "ksp/orbit/patched_conic_solver.hpp"
#include "ksp/orbit/time_warp.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/science/science.hpp"
#include "ksp/serenity/base_servo.hpp"
#include "ksp/space_center/pqs_city.hpp"
#include "ksp/vessel/vessel.hpp"
#include "ksp/vessel/vessel_autopilot.hpp"

namespace ksp::host {

namespace {

constexpr int kUpperCenter = 0, kUpperLeft = 1;  // ScreenMessageStyle.cs
constexpr int kAntennaSlots = 3;                 // the first of three; 1 and 2 are the time warp's (kspcore_frame.h)

struct Said {
    std::vector<std::string>* texts;
    float seconds;
    int style;
};
const std::string kAlarm = "<color=orange>";  // parts that broke or burned up: 6 s, UPPER_CENTER, in every module that says it so

std::vector<Said> ModuleMessages() {
    return {
        {&ParachuteEnvironment::screenMessages, 6.0f, kUpperLeft},                    // ModuleParachute.cs: a chute that burned up, or that cannot open in a closed bay
        {&DeployablesEnvironment::screenMessages, 5.0f, kUpperLeft},                  // ModuleDeployablePart.cs:355, :1011: a panel, radiator or antenna that broke
        {&AnimationModulesEnvironment::screenMessages, 5.0f, kUpperLeft},             // ModuleAnimateGeneric.cs:556: closed in
        {&DockingEnvironment::screenMessages, 5.0f, kUpperCenter},                    // ModuleDockingNode.cs: a port that cannot be locked while it moves
        {&AutopilotEnvironment::screenMessages, 5.0f, kUpperCenter},                  // VesselAutopilot.cs: why SAS went off
        {&Expansions::Serenity::ServoEnvironment::screenMessages, 5.0f, kUpperCenter},  // BaseServo.cs:285
    };
}

}  // namespace

void ShowModuleMessages(const ScreenLine& show) {
    for (const Said& s : ModuleMessages()) {
        if (s.texts->empty()) continue;
        std::vector<std::string> now;
        now.swap(*s.texts);
        for (const std::string& text : now) {
            const bool alarm = text.compare(0, kAlarm.size(), kAlarm) == 0;
            show(text, alarm ? 6.0f : s.seconds, alarm ? kUpperCenter : s.style, 0);
        }
    }
}

void InstallFlightHooks(ScreenLine show) {
    for (const Said& s : ModuleMessages()) s.texts->clear();  // of an earlier flight
    // ModuleDataTransmitter.cs:187-189: how far a transmission is, that it is done, why it cannot start
    TransmitterEnvironment::postScreenMessage = [show](const std::string& text, int object) { show(text, 4.0f, kUpperLeft, kAntennaSlots + object); };
    // PatchedConicSolver.cs:195: a maneuver node that cannot be kept
    PatchedConicSolver::PostScreenMessage = [show](const std::string& text, float seconds) { show(text, seconds, kUpperCenter, 0); };
    // FinePrint: a contract's vessel enters or leaves a survey site, holds an orbit, is in use by another contract
    Contracts::Lite::FinePrintEnvironment::postScreenMessage = [show = std::move(show)](const std::string& text, float seconds, Contracts::Lite::ScreenMessageStyle style) {
        show(text, seconds, static_cast<int>(style), 0);
    };
    // ModuleDockingNode.cs:1252-1271, :1862, :1868: "Set as Target" on a port did nothing, and its menu never offered "Unset Target"
    DockingEnvironment::vesselTarget = [] { return FlightGlobals::VesselTarget(); };
    DockingEnvironment::setVesselTarget = [](ITargetable* t) { FlightGlobals::SetVesselTarget(t); };
    // ModuleDockingNode.cs:1450, :1455, :1531: the controls stayed deflected as the vessels docked
    DockingEnvironment::setNeutralControls = [] { FlightInputHandler::SetNeutralControls(); };
    // ModuleCommand.cs:295: "Control: Forward / Reversed / Up" of a cockpit or probe core changed its label only
    CommandEnvironment::setPartReferenceTransform = [](ModuleCommand& m, ControlPoint& point) {
        Part* p = dynamic_cast<Part*>(m.part);
        if (p == nullptr) return;
        PartTransform local;
        local.rotation = point.localRotation;
        p->SetReferenceTransform(point.name, local);
    };
    // Vessel.cs:1229, :1219, :1224: the names a landed vessel is shown with
    Vessel::env.biomeDisplayName = [](CelestialBody& body, const std::string& biome) { return ScienceUtil::GetBiomedisplayName(&body, biome, false); };
    Vessel::env.miniBiomeDisplayNameByUnityTag = [](const std::string& tag) { return ResearchAndDevelopment::GetMiniBiomedisplayNameByUnityTag(tag, false); };
    // ModuleScienceExperiment.cs:397, :593: an experiment that a kerbal does with something from the inventory was never offered
    ScienceModuleEnvironment::inventoryContainsPart = [](PartModule& inventory, const std::string& part) {
        auto* i = dynamic_cast<ModuleInventoryPart*>(&inventory);
        return i != nullptr && i->ContainsPart(part);
    };
}

void ClearFlightHooks() {
    TransmitterEnvironment::postScreenMessage = nullptr;
    PatchedConicSolver::PostScreenMessage = nullptr;
    Contracts::Lite::FinePrintEnvironment::postScreenMessage = nullptr;
    DockingEnvironment::vesselTarget = nullptr;
    DockingEnvironment::setVesselTarget = nullptr;
    DockingEnvironment::setNeutralControls = nullptr;
    CommandEnvironment::setPartReferenceTransform = nullptr;
    Vessel::env.biomeDisplayName = nullptr;
    Vessel::env.miniBiomeDisplayNameByUnityTag = nullptr;
    ScienceModuleEnvironment::inventoryContainsPart = nullptr;
}

void InstallCareerHooks() {
    // ModuleDataTransmitter.cs:435-438: what a laboratory sends (the science was gone, and the laboratory never sent again), an orbital survey, and the
    // progress nodes and contracts that wait for a transmission
    TransmitterEnvironment::onTriggeredDataTransmission = [](const CommNet::TransmissionItem& d, Vessel* v, bool aborted) {
        const std::shared_ptr<ScienceSubject> subject = ResearchAndDevelopment::GetSubjectByID(d.subjectID);
        ScienceData data(d.dataAmount, d.scienceValueRatio, d.baseTransmitValue, d.transmitBonus, d.subjectID, subject ? subject->title : std::string(), d.triggered,
                         d.container);
        events::GameEvents::OnTriggeredDataTransmission.Fire(&data, v, aborted);
    };
    // CelestialBodyScience.cs:32, :62: the "science from <body>" milestones and their rewards
    KSPAchievements::CelestialBodyScience::subjectIsFromBody = [](ScienceSubject* s, CelestialBody* b) { return s != nullptr && b != nullptr && s->IsFromBody(*b); };
    KSPAchievements::CelestialBodyScience::dataAmount = [](ScienceData* d) { return d->dataAmount; };
    // PointOfInterest.cs:117, ProgressNode.cs:263: finding an anomaly gives a technology
    KSPAchievements::PointOfInterest::pqsCitySeed = [](const std::string& name, const std::string& body) { return PQSCity::GetPQSCitySeed(name, body); };
    CareerEnvironment& c = CareerEnvironment::Current();
    c.rndNextUnavailableNodeCount = [] { return static_cast<int>(RDTechTree::GetNextUnavailableNodes().size()); };
    c.rndUnlockNextUnavailableNode = [](int index) {
        const std::shared_ptr<ProtoTechNode> node = RDTechTree::GetNextUnavailableNodes().at(static_cast<size_t>(index));
        ResearchAndDevelopment::Instance->UnlockProtoTechNode(*node);
        return ResearchAndDevelopment::GetTechnologyTitle(node->techID);
    };
    // KSCFacilityLevelText.cs:189: the line on surface samples in a facility's level list
    c.rndSurfaceSampleExperiment = [](float& level) {
        const ScienceExperiment* e = ResearchAndDevelopment::GetExperiment("surfaceSample");
        if (e == nullptr) return false;
        level = e->requiredExperimentLevel;
        return true;
    };
    // ScenarioAchievements.cs:223: a vessel with seats counted as a satellite
    c.actualCrewCapacity = [] { return ksp::Contracts::Lite::ActualCrewCapacity(); };
    // contracts are not renewed one by one while time runs fast (TimeWarp.CurrentRate, ContractSystem.cs:579)
    Contracts::ContractsEnvironment::Current().timeWarpRate = [] { return TimeWarp::CurrentRate(); };
    // ModuleToggleCrossfeed.cs:200: the crossfeed switch was there before its technology was researched
    ModuleToggleCrossfeed::technologyAvailable = [](const std::string& tech) { return ResearchAndDevelopment::GetTechnologyState(tech) == RDTech_State::Available; };
    // PartLoader.cs:2139: the cargo parts of the inventory panel, before they are researched
    InventoryEnvironment::partModelPurchased = [](const AvailablePart& p) { return ResearchAndDevelopment::PartModelPurchased(&p); };
    // ModuleExperienceManagement.cs:28: no levelling up without a signal, once the scene runs the network
    ModuleExperienceManagement::commNetHasNoSignal = [](Vessel& v) {
        return CommNet::CommNetNetwork::Initialized() && CommNet::CommNetScenario::CommNetEnabled() &&
               (v.connection == nullptr || v.connection->Signal() == CommNet::SignalStrength::None);
    };
    // ModuleExperienceManagement.cs:41, :48: levelling up the crew cost nothing
    ModuleExperienceManagement::fundingCanAfford = [](float v) { return Funding::CanAfford(v); };
    ModuleExperienceManagement::fundingAddFunds = [](float v) {
        if (Funding::Instance != nullptr) Funding::Instance->AddFunds(static_cast<double>(v), TransactionReasons::Vessels);
    };
    // ResearchAndDevelopment.cs:1162, FinePrint/Utilities/StringUtilities.cs:467 (no style, not verbose, science only): how much science a transmission gave, in its message
    ScienceEnvironment::formatScienceReward = [](float amount, TransactionReasons reason) {
        const float sum = amount + (ScienceEnvironment::currencyEffectDelta ? ScienceEnvironment::currencyEffectDelta(reason, amount) : 0.0f);
        const std::string text = career::FormatNumber(sum, "N0");
        return ResearchAndDevelopment::Instance == nullptr || text == "0" ? std::string() : text + " " + KSP::Localization::Localizer::Format("#autoLOC_7001032") + " ";
    };
}

void ClearCareerHooks() {
    TransmitterEnvironment::onTriggeredDataTransmission = nullptr;
    KSPAchievements::CelestialBodyScience::subjectIsFromBody = nullptr;
    KSPAchievements::CelestialBodyScience::dataAmount = nullptr;
    KSPAchievements::PointOfInterest::pqsCitySeed = nullptr;
    CareerEnvironment& c = CareerEnvironment::Current();
    c.rndNextUnavailableNodeCount = nullptr;
    c.rndUnlockNextUnavailableNode = nullptr;
    c.rndSurfaceSampleExperiment = nullptr;
    c.actualCrewCapacity = nullptr;
    Contracts::ContractsEnvironment::Current().timeWarpRate = nullptr;
    ModuleToggleCrossfeed::technologyAvailable = nullptr;
    InventoryEnvironment::partModelPurchased = nullptr;
    ModuleExperienceManagement::commNetHasNoSignal = nullptr;
    ModuleExperienceManagement::fundingCanAfford = nullptr;
    ModuleExperienceManagement::fundingAddFunds = nullptr;
    ScienceEnvironment::formatScienceReward = nullptr;
}

}  // namespace ksp::host
