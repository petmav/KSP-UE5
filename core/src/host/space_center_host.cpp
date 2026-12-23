// WP-46a: see space_center_host.hpp.
#include "space_center_host.hpp"
#include "career_host.hpp"

#include <stdexcept>

#include "kspcore/kspcore_space_center.h"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/config/config_node.hpp"
#include "ksp/core/coroutine.hpp"
#include "ksp/core/timing_manager.hpp"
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
    RailsVessels rails;  // WP-FIX-12: the game's vessels, unloaded, on rails
    PlayerLoop* loop = nullptr;
    uint32_t activeVessel = 0;  // persistentId of the save's active vessel, 0: none
    explicit Impl(CareerHost& c) : career(c) {}

    // Planetarium.FixedUpdate and the vessels; FlightState.universalTime is the time a save of the game as it is has
    void FixedUpdate() {
        rails.FixedUpdate();
        if (game->flightState) game->flightState->universalTime = Planetarium::fetch->time;
    }
    void Update() {
        rails.Update();
        // VesselRetrieval.cs:68: the recovered vessels are gone from the save
        if (career.RecoveryFrame()) GamePersistence::SaveGame(game->Updated(), "persistent", HighLogic::SaveFolder(), SaveMode::OVERWRITE);
    }
    void LateUpdate() { rails.LateUpdate(); }

    // Game.cs:387 `flightState = new FlightState()`: the vessels as they are now. Its active vessel is 0 where nothing is flown
    // (FlightState.cs:96); the save's stays here, because this host's "fly the last vessel" reads it (GameHost::FlyVessel).
    std::shared_ptr<FlightState> Capture() const {
        auto now = std::make_shared<FlightState>();
        for (size_t i = 0; activeVessel != 0 && i < now->protoVessels.size(); ++i)
            if (now->protoVessels[i]->persistentId == activeVessel) now->activeVesselIdx = static_cast<int>(i);
        return now;
    }
};

SpaceCenterHost::SpaceCenterHost(CareerHost& career) : impl_(std::make_unique<Impl>(career)) {}
SpaceCenterHost::~SpaceCenterHost() { End(); }

void SpaceCenterHost::SetPrefabData(const std::string& text) { impl_->career.SetPrefabData(text); }

bool SpaceCenterHost::Active() const { return impl_->game != nullptr; }

void SpaceCenterHost::Start(Game& game, CoroutineScheduler& scheduler, PlayerLoop& loop, const std::string& gameRoot, const RailsVessels::World& world) {
    End();
    Impl& m = *impl_;
    m.career.Prepare(scheduler, gameRoot, *world.home);
    m.game = &game;
    m.loop = &loop;
    // The scene loads the save (SpaceCenterMain.cs:17). A game that has not flown yet has no flight state; KSP saves it here, which gives it
    // one (SpaceCenterMain.cs:23, Game.cs:410). The contract templates read it without asking (ProgressUtilities.cs:245).
    if (game.flightState) RailsVessels::Reread(game);
    m.rails.Begin(world, game.flightState ? game.flightState->universalTime : Planetarium::fetch->time);
    if (!game.flightState) game.flightState = std::make_shared<FlightState>();
    const std::vector<std::shared_ptr<ProtoVessel>>& saved = game.flightState->protoVessels;
    const int active = game.flightState->activeVesselIdx;
    m.activeVessel = active >= 0 && active < static_cast<int>(saved.size()) ? saved[static_cast<size_t>(active)]->persistentId : 0;
    // Game.Load (Game.cs:539). The roster fills its applicant list from the name tables: without them it is left as the save has it
    ScenarioRunner::SetProtoModules(game.scenarios);
    if (game.CrewRoster && m.career.CrewNames()) game.CrewRoster->Init(game);
    game.flightState->Load();
    m.rails.Started();
    SaveEnvironment::Current().captureFlightState = [&m] { return m.Capture(); };
    m.career.Start();
    ksp::ui::sc::AdministrationOpen();
    if (m.career.CrewNames()) ksp::ui::sc::AstronautOpen();
    loop.AddScript("KspHost.SpaceCenter", PlayerLoop::TimingOrderKey(TimingManager::TimingStage::Normal), Delegate<void()>::Bind(&m, &Impl::Update),
                   Delegate<void()>::Bind(&m, &Impl::FixedUpdate), Delegate<void()>::Bind(&m, &Impl::LateUpdate));
}

void SpaceCenterHost::End() {
    Impl& m = *impl_;
    if (!Active()) return;
    ksp::ui::sc::AdministrationClose();
    SaveEnvironment::Current().captureFlightState = nullptr;
    m.loop->RemoveScript("KspHost.SpaceCenter");
    m.loop = nullptr;
    m.game = nullptr;
    m.career.End();
    m.rails.End();  // after the contracts and the progress nodes, which point at vessels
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
