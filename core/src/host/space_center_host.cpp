// WP-46a: see space_center_host.hpp.
#include "space_center_host.hpp"
#include "career_host.hpp"

#include <stdexcept>

#include "kspcore/kspcore_space_center.h"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/config/config_node.hpp"
#include "ksp/core/coroutine.hpp"
#include "ksp/modules/scenario_runner.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/game_persistence.hpp"
#include "ksp/save/proto_vessel.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/science/science.hpp"
#include "ksp/space_center/space_center_building.hpp"
#include "ksp/host/game_host.hpp"
#include "host_internal.hpp"

namespace ksp::host {
namespace {

namespace sc = ksp::ui::sc;

}  // namespace

struct SpaceCenterHost::Impl {
    CareerHost& career;
    Game* game = nullptr;
    sc::ActionResult last;
    int lastCommand = 0;
    explicit Impl(CareerHost& c) : career(c) {}
};

SpaceCenterHost::SpaceCenterHost(CareerHost& career) : impl_(std::make_unique<Impl>(career)) {}
SpaceCenterHost::~SpaceCenterHost() { End(); }

void SpaceCenterHost::SetPrefabData(const std::string& text) { impl_->career.SetPrefabData(text); }

bool SpaceCenterHost::Active() const { return impl_->game != nullptr; }

void SpaceCenterHost::Start(Game& game, CoroutineScheduler& scheduler, const std::string& gameRoot, CelestialBody& home) {
    End();
    Impl& m = *impl_;
    m.career.Prepare(scheduler, gameRoot, home);
    m.game = &game;
    // A game that has not flown yet has no flight state; KSP saves it here, which gives it one (SpaceCenterMain.cs:23, Game.cs:410).
    // The contract templates read it without asking (ProgressUtilities.cs:245).
    if (!game.flightState) {
        game.flightState = std::make_shared<FlightState>();
        if (Planetarium::fetch != nullptr) game.flightState->universalTime = Planetarium::fetch->time;
    }
    // Planetarium at the space center: universal time runs on from the save's
    if (Planetarium::fetch != nullptr && game.flightState) Planetarium::fetch->time = game.flightState->universalTime;
    // the roster fills its applicant list from the name tables: without them it is left as the save has it
    if (game.CrewRoster && m.career.CrewNames()) game.CrewRoster->Init(game);
    // What Game.Load does for the modules (Game.cs:560): the scene's ScenarioRunner takes the game's scenario modules (the flight
    // state's vessels are not made: the screens read the ProtoVessels)
    ScenarioRunner::SetProtoModules(game.scenarios);
    // the flight scene's Vessel objects are gone: its ProtoVessels must not point at them
    if (game.flightState)
        for (const std::shared_ptr<ProtoVessel>& pv : game.flightState->protoVessels) pv->vesselRef = nullptr;
    // the flight state of a save made here is the one the game holds (KSP has its vessels in FlightGlobals, this scene does not:
    // Game.Updated would write an empty one, Game.cs:424)
    SaveEnvironment::Current().captureFlightState = [&game] { return game.flightState; };
    m.career.Start();
    ksp::ui::sc::AdministrationOpen();
    if (m.career.CrewNames()) ksp::ui::sc::AstronautOpen();
}

// Planetarium.cs FixedUpdate: time += fixedDeltaTime (the space center runs at warp 1); FlightState.universalTime is what is saved
void SpaceCenterHost::Advance(double dt) {
    if (!Active() || Planetarium::fetch == nullptr) return;
    Planetarium::fetch->time += dt;
    if (impl_->game->flightState) impl_->game->flightState->universalTime = Planetarium::fetch->time;
    // VesselRetrieval.cs:67: the recovered vessels are gone from the save
    if (impl_->career.RecoveryFrame())
        GamePersistence::SaveGame(impl_->game->Updated(), "persistent", HighLogic::SaveFolder(), SaveMode::OVERWRITE);
}

void SpaceCenterHost::End() {
    Impl& m = *impl_;
    if (!Active()) return;
    ksp::ui::sc::AdministrationClose();
    SaveEnvironment::Current().captureFlightState = nullptr;
    m.game = nullptr;
    m.career.End();
}

SpaceCenterBuilding* SpaceCenterHost::Building(const std::string& facilityName) { return impl_->career.Building(facilityName); }
const std::vector<std::string>& SpaceCenterHost::FacilityNames() const { return impl_->career.FacilityNames(); }
const sc::ActionResult& SpaceCenterHost::LastResult() const { return impl_->last; }
int SpaceCenterHost::LastCommand() const { return impl_->lastCommand; }

bool SpaceCenterHost::Command(int kind, double d0, const std::string& text) {
    if (kind < KSPCORE_CMD_RD_RESEARCH || kind > KSPCORE_CMD_FACILITY_REPAIR) return false;
    Impl& m = *impl_;
    m.lastCommand = kind;
    m.last = sc::ActionResult{};
    if (!Active()) return true;
    switch (kind) {
        case KSPCORE_CMD_RD_RESEARCH: m.last = sc::RDResearch(text); break;
        case KSPCORE_CMD_RD_PURCHASE_ALL: m.last = sc::RDPurchaseAll(text); break;
        case KSPCORE_CMD_RD_PURCHASE_PART: {
            const auto& byName = SaveEnvironment::Current().getPartInfoByName;
            const AvailablePart* ap = byName ? byName(text) : nullptr;
            if (ap != nullptr) m.last = sc::RDPurchasePart(ap->TechRequired, text);
            break;
        }
        case KSPCORE_CMD_CREW_HIRE: m.last = sc::AstronautHire(text); break;
        case KSPCORE_CMD_CREW_DISMISS: m.last = sc::AstronautDismiss(text); break;
        case KSPCORE_CMD_CONTRACT_ACCEPT: m.last = sc::MissionAccept(text); break;
        case KSPCORE_CMD_CONTRACT_DECLINE: m.last = sc::MissionDecline(text); break;
        case KSPCORE_CMD_CONTRACT_CANCEL: m.last = sc::MissionCancel(text); break;
        case KSPCORE_CMD_STRATEGY_ACTIVATE: m.last = sc::AdministrationActivate(text, static_cast<float>(d0)); break;
        case KSPCORE_CMD_STRATEGY_DEACTIVATE: m.last = sc::AdministrationDeactivate(text); break;
        case KSPCORE_CMD_FACILITY_UPGRADE:
            if (SpaceCenterBuilding* b = Building(text)) m.last = sc::FacilityUpgrade(*b);
            break;
        case KSPCORE_CMD_FACILITY_REPAIR:
            if (SpaceCenterBuilding* b = Building(text)) m.last = sc::FacilityRepair(*b);
            break;
        default: break;
    }
    // KSP saves "persistent" when the player leaves the screen an action was made on (RDSceneSpawner.cs:40, ACSceneSpawner.cs:29,
    // AdministrationSceneSpawner.cs:29, MCSceneSpawner.cs:28) and on an upgrade or repair (SpaceCenterBuilding.cs:846, :867). The
    // host has no screen to leave: every action that succeeds saves.
    if (m.last.ok) SavePersistent();
    return true;
}

// the game Updated() with what the modules hold, as GamePersistence writes it
void SpaceCenterHost::SavePersistent() {
    if (!Active()) return;
    impl_->career.Sync();
    GamePersistence::SaveGame(impl_->game->Updated(), "persistent", HighLogic::SaveFolder(), SaveMode::OVERWRITE);
}

}  // namespace ksp::host
