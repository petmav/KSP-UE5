// WP-58b: debug_screens.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/; "Screens/" is
// KSP/UI/Screens/DebugToolbar/Screens/. The command syntax is ours (KSP has buttons, toggles and sliders); what a button does is KSP's.
#include "debug_screens.hpp"

#include <limits>
#include <memory>

#include "ksp/career/game_variables.hpp"
#include "ksp/career/upgradeables.hpp"
#include "ksp/contracts/contract.hpp"
#include "ksp/contracts/contract_system.hpp"
#include "ksp/database/game_database.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/dotnet/random.hpp"
#include "ksp/kerbals/crew_generator.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/unity/random.hpp"
#include "kspcore/kspcore_debug.h"

namespace ksp::host {

using Contracts::Contract;
using Contracts::ContractSystem;
using KSP::Localization::Localizer;

namespace {

std::vector<std::string> Words(const std::string& s) {
    std::vector<std::string> out(1);
    for (char c : s) {
        if (c == ' ') {
            if (!out.back().empty()) out.emplace_back();
        } else {
            out.back() += c;
        }
    }
    if (out.back().empty()) out.pop_back();
    return out;
}

std::string Lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

const char* StateName(int s) {
    static const char* const names[] = {"Generated", "Offered", "OfferExpired", "Declined",  "Cancelled",
                                        "Active",    "Completed", "DeadlineExpired", "Failed", "Withdrawn"};
    return s >= 0 && s < 10 ? names[s] : "?";
}
const char* const kPrestige[] = {"trivial", "significant", "exceptional"};
const char* const kStatus[] = {"Available", "Assigned", "Dead", "Missing"};
const char* const kType[] = {"Crew", "Applicant", "Unowned", "Tourist"};

DebugContractRow ContractRow(Contract& c, int index, bool finished) {
    DebugContractRow r;
    r.index = index;
    r.finished = finished ? 1 : 0;
    r.state = static_cast<int32_t>(c.ContractState());
    r.prestige = static_cast<int32_t>(c.Prestige());
    r.canDecline = c.CanBeDeclined() ? 1 : 0;
    r.canCancel = c.CanBeCancelled() ? 1 : 0;
    r.type = c.TypeName();
    r.title = c.Title();
    return r;
}

Game* TheGame() { return HighLogic::CurrentGame(); }

}  // namespace

// ---- physics (Screens/Physics/ScreenAero.cs:49-120, ScreenDrag.cs:45-131, ScreenThermal.cs:79-208, ScreenPhysics.cs:27-55) ----------

#define WP58_SWITCH(n) \
    {#n, true, [] { return PhysicsGlobals::n() ? 1.0 : 0.0; }, [](double v) { PhysicsGlobals::Set##n(v != 0.0); }}
#define WP58_NUMBER(n, T) \
    {#n, false, [] { return static_cast<double>(PhysicsGlobals::n()); }, [](double v) { PhysicsGlobals::Set##n(static_cast<T>(v)); }}

const std::vector<DebugPhysicsGlobal>& DebugPhysicsGlobals() {
    static const std::vector<DebugPhysicsGlobal> globals = {
        WP58_SWITCH(ApplyDrag), WP58_SWITCH(DragCubesUseSpherical), WP58_SWITCH(DragUsesAcceleration), WP58_SWITCH(ApplyDragToNonPhysicsParts),
        WP58_SWITCH(ApplyDragToNonPhysicsPartsAtParentCoM), WP58_NUMBER(DragMultiplier, float), WP58_NUMBER(DragCubeMultiplier, float),
        WP58_NUMBER(AngularDragMultiplier, float), WP58_NUMBER(LiftMultiplier, float), WP58_NUMBER(LiftDragMultiplier, float),
        WP58_NUMBER(BodyLiftMultiplier, float), WP58_SWITCH(ThermalRadiationEnabled), WP58_NUMBER(RadiationFactor, double),
        WP58_SWITCH(ThermalConductionEnabled), WP58_NUMBER(ConductionFactor, double), WP58_SWITCH(ThermalConvectionEnabled),
        WP58_NUMBER(MachConvectionFactor, double), WP58_NUMBER(InternalHeatProductionFactor, double), WP58_NUMBER(NewtonianTemperatureFactor, double),
        WP58_NUMBER(SolarLuminosityAtHome, double), WP58_NUMBER(SolarInsolationAtHome, double),
        // what the shell draws
        WP58_SWITCH(AeroForceDisplay), WP58_NUMBER(AeroForceDisplayScale, float), WP58_SWITCH(AeroDataDisplay), WP58_SWITCH(AeroGUIDisplay),
        WP58_SWITCH(ThermalDataDisplay), WP58_SWITCH(ThermoGUIDisplay), WP58_SWITCH(ThermalColorsDebug), WP58_SWITCH(AutoStrutDisplay),
    };
    return globals;
}
#undef WP58_SWITCH
#undef WP58_NUMBER

bool DebugPhysics::Set(const std::string& name, double value) {
    if (PhysicsGlobals::Instance() == nullptr) return false;
    for (const DebugPhysicsGlobal& g : DebugPhysicsGlobals())
        if (Lower(name) == Lower(g.name)) {
            originals_.try_emplace(g.name, g.get());
            g.set(value);
            return true;
        }
    return false;
}

double DebugPhysics::Original(const DebugPhysicsGlobal& g) const {
    const auto it = originals_.find(g.name);
    return it != originals_.end() ? it->second : g.get();
}

void DebugPhysics::Reset() {
    if (PhysicsGlobals::Instance() == nullptr) return;
    for (const DebugPhysicsGlobal& g : DebugPhysicsGlobals())
        if (const auto it = originals_.find(g.name); it != originals_.end()) g.set(it->second);
    originals_.clear();
}

void PhysicsCommand(const DebugOut& out, DebugPhysics& physics, const std::string& arg) {
    const std::vector<std::string> a = Words(arg);
    if (PhysicsGlobals::Instance() == nullptr) return out.fail(KSPCORE_CONSOLE_UNAVAILABLE, "no PhysicsGlobals");
    if (a.empty() || (a.size() == 1 && a[0] == "list")) {
        for (const DebugPhysicsGlobal& g : DebugPhysicsGlobals())
            out.log(std::string(g.name) + " " + (g.isSwitch ? std::string(g.get() != 0.0 ? "on" : "off") : dotnet::FormatDoubleG(g.get())));
        return;
    }
    if (a.size() == 1 && a[0] == "reset") {
        physics.Reset();
        out.log("physics globals reset");
        return;
    }
    if (a.size() == 3 && a[0] == "set") {
        double value = 0.0;
        for (const DebugPhysicsGlobal& g : DebugPhysicsGlobals()) {
            if (Lower(a[1]) != Lower(g.name)) continue;
            if (g.isSwitch ? (a[2] != "on" && a[2] != "off") : !dotnet::TryParseDouble(a[2], value))
                return out.fail(KSPCORE_CONSOLE_BAD_ARGS, std::string("bad value for ") + g.name);
            if (g.isSwitch) value = a[2] == "on" ? 1.0 : 0.0;
            physics.Set(g.name, value);
            out.log(std::string(g.name) + " " + a[2]);
            return;
        }
        return out.fail(KSPCORE_CONSOLE_BAD_ARGS, "no such physics global: " + a[1] + " (/physics lists them)");
    }
    out.fail(KSPCORE_CONSOLE_BAD_ARGS, "usage: /physics [list] | set name value | reset");
}

// ---- contracts (Screens/Contract) ------------------------------------------------------------------------------------------------------

std::vector<DebugContractRow> DebugContracts() {
    std::vector<DebugContractRow> rows;
    if (ContractSystem::Instance == nullptr) return rows;
    int i = 0;
    for (const auto& c : ContractSystem::Instance->Contracts()) rows.push_back(ContractRow(*c, i++, false));
    i = 0;
    for (const auto& c : ContractSystem::Instance->ContractsFinished()) rows.push_back(ContractRow(*c, i++, true));
    return rows;
}

// ScreenContractList.cs: the current and the finished contracts
void ContractsList(const DebugOut& out, const std::string&) {
    if (ContractSystem::Instance == nullptr) return out.fail(KSPCORE_CONSOLE_UNAVAILABLE, "N/A: no contract system in this scene or game mode");
    const std::vector<DebugContractRow> rows = DebugContracts();
    for (const DebugContractRow& r : rows)
        out.log(std::string(r.finished != 0 ? "finished " : "") + std::to_string(r.index) + " " + StateName(r.state) + " " + kPrestige[r.prestige] + " " + r.type +
                ": " + r.title);
    if (rows.empty()) out.log("no contracts");
}

void ContractCommand(const DebugOut& out, const std::string& arg) {
    const std::vector<std::string> a = Words(arg);
    const char* const usage =
        "usage: /contract types | add Type [trivial|significant|exceptional] | accept|complete|decline|cancel index | remove finishedindex | resetweights | "
        "regenerate | clearcurrent | clearfinished";
    if (a.empty()) return out.fail(KSPCORE_CONSOLE_BAD_ARGS, usage);
    const std::string& verb = a[0];
    // ScreenAddContracts.cs:50 RefreshItems
    if (verb == "types") {
        for (const auto& t : ContractSystem::ContractTypes) out.log(t.name);
        return;
    }
    ContractSystem* const system = ContractSystem::Instance;
    if (system == nullptr) return out.fail(KSPCORE_CONSOLE_UNAVAILABLE, "N/A: no contract system in this scene or game mode");
    // ScreenContractTools.cs:52-69
    if (verb == "resetweights") {
        ContractSystem::ResetWeights();
        return out.log("contract weights reset");
    }
    if (verb == "regenerate") {
        system->RebuildContracts();
        return out.log("contracts regenerated");
    }
    if (verb == "clearcurrent") {
        system->ClearContractsCurrent();
        return out.log("current contracts cleared");
    }
    if (verb == "clearfinished") {
        system->ClearContractsFinished();
        return out.log("finished contracts cleared");
    }
    // ScreenContractNewItem.cs:44 GenerateContract
    if (verb == "add") {
        if (a.size() < 2 || a.size() > 3) return out.fail(KSPCORE_CONSOLE_BAD_ARGS, usage);
        int prestige = 0;
        if (a.size() == 3) {
            prestige = -1;
            for (int i = 0; i < 3; ++i)
                if (Lower(a[2]) == kPrestige[i]) prestige = i;
            if (prestige < 0) return out.fail(KSPCORE_CONSOLE_BAD_ARGS, usage);
        }
        if (!ContractSystem::HasContractType(a[1])) return out.fail(KSPCORE_CONSOLE_BAD_ARGS, "no such contract type: " + a[1] + " (/contract types)");
        const int seed = UnityRandom::Global().Range(std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max());
        std::unique_ptr<Contract> contract = system->GenerateContract(seed, static_cast<Contract::ContractPrestige>(prestige), a[1]);
        if (contract == nullptr) return out.fail(KSPCORE_CONSOLE_REFUSED, "Contract of type '" + a[1] + "' could not be generated.");
        Contract& c = *contract;
        system->Contracts().push_back(std::move(contract));
        c.Offer();
        return out.log("added " + std::to_string(system->Contracts().size() - 1) + " " + c.Title());
    }
    // ScreenContractExistingItem.cs:93 (left button), :113 (right button)
    const bool finished = verb == "remove";
    if (verb != "accept" && verb != "complete" && verb != "decline" && verb != "cancel" && !finished) return out.fail(KSPCORE_CONSOLE_BAD_ARGS, usage);
    auto& list = finished ? system->ContractsFinished() : system->Contracts();
    int32_t index = 0;
    if (a.size() != 2 || !dotnet::TryParseInt32(a[1], index) || index < 0 || index >= static_cast<int>(list.size()))
        return out.fail(KSPCORE_CONSOLE_BAD_ARGS, "no such contract (/contracts lists them)");
    Contract& c = *list[static_cast<size_t>(index)];
    const std::string title = c.Title();
    if (finished) {
        list.erase(list.begin() + index);
        return out.log("removed " + title);
    }
    const Contract::State state = c.ContractState();
    bool done = false;
    if (verb == "accept" && state == Contract::State::Offered) done = c.Accept();
    else if (verb == "complete" && state == Contract::State::Active) done = c.Complete();
    else if (verb == "decline" && state == Contract::State::Offered && c.CanBeDeclined()) done = c.Decline();
    else if (verb == "cancel" && state == Contract::State::Active && c.CanBeCancelled()) done = c.Cancel();
    if (!done) return out.fail(KSPCORE_CONSOLE_REFUSED, "cannot " + verb + " a contract that is " + StateName(static_cast<int>(state)) + ": " + title);
    out.log(verb + ": " + title);
}

// ---- kerbals (Screens/GamePlay) --------------------------------------------------------------------------------------------------------

std::vector<DebugKerbalRow> DebugKerbals() {
    std::vector<DebugKerbalRow> rows;
    Game* const game = TheGame();
    if (game == nullptr || game->CrewRoster == nullptr) return rows;
    KerbalRoster& roster = *game->CrewRoster;
    for (int i = 0; i < roster.Count(); ++i) {
        const KerbalRoster::PCM p = roster[i];
        DebugKerbalRow r;
        r.name = p->name().value_or("");
        r.trait = p->trait.value_or("");
        r.type = static_cast<int32_t>(p->type());
        r.status = static_cast<int32_t>(p->rosterStatus());
        r.gender = static_cast<int32_t>(p->gender());
        r.level = p->experienceLevel;
        r.experience = p->experience;
        r.courage = p->courage;
        r.stupidity = p->stupidity;
        r.badass = p->isBadass ? 1 : 0;
        r.veteran = p->veteran ? 1 : 0;
        rows.push_back(std::move(r));
    }
    return rows;
}

// KerbalScreen.cs:72 UpdateRoster, KerbalScreenItem.cs Setup
void KerbalsList(const DebugOut& out, const std::string&) {
    Game* const game = TheGame();
    if (game == nullptr || game->CrewRoster == nullptr) return out.fail(KSPCORE_CONSOLE_UNAVAILABLE, "no game");
    for (const DebugKerbalRow& r : DebugKerbals())
        out.log(r.name + " | " + r.trait + " | " + kType[r.type] + " | level " + std::to_string(r.level) + " | xp " + dotnet::FormatDoubleG(r.experience) +
                " | " + kStatus[r.status]);
}

namespace {

// the options of /kerbal create and edit; the words without "=" (and not a flag) are the name
struct KerbalOptions {
    std::string name, trait;
    int gender = -1, level = -1, badass = -1, veteran = -1;
    double courage = -1.0, stupidity = -1.0;
};

bool ParseKerbal(const std::vector<std::string>& a, KerbalOptions& o) {
    for (size_t i = 1; i < a.size(); ++i) {
        const size_t eq = a[i].find('=');
        const std::string key = Lower(eq == std::string::npos ? a[i] : a[i].substr(0, eq));
        const std::string value = eq == std::string::npos ? std::string() : Lower(a[i].substr(eq + 1));
        if (eq == std::string::npos) {
            if (key == "veteran") o.veteran = 1;
            else if (key == "badass") o.badass = 1;
            else o.name += (o.name.empty() ? "" : " ") + a[i];
        } else if (key == "gender" && (value == "male" || value == "female")) {
            o.gender = value == "female" ? 1 : 0;
        } else if (key == "class" || key == "trait") {
            if (value == "pilot") o.trait = KerbalRoster::pilotTrait;
            else if (value == "engineer") o.trait = KerbalRoster::engineerTrait;
            else if (value == "scientist") o.trait = KerbalRoster::scientistTrait;
            else if (value == "tourist") o.trait = KerbalRoster::touristTrait;
            else return false;
        } else if (key == "level") {
            int32_t n = 0;
            if (!dotnet::TryParseInt32(value, n) || n < 0 || n > 5) return false;
            o.level = n;
        } else if (key == "courage" || key == "stupidity") {
            double d = 0.0;
            if (!dotnet::TryParseDouble(value, d) || d < 0.0 || d > 1.0) return false;  // the sliders (ScreenKerbalCreate.cs:170-175)
            (key == "courage" ? o.courage : o.stupidity) = d;
        } else if ((key == "veteran" || key == "badass") && (value == "on" || value == "off")) {
            (key == "veteran" ? o.veteran : o.badass) = value == "on" ? 1 : 0;
        } else {
            return false;
        }
    }
    return true;
}

}  // namespace

void KerbalCommand(const DebugOut& out, const std::string& arg) {
    const std::vector<std::string> a = Words(arg);
    const char* const usage =
        "usage: /kerbal create [name] [gender=male|female] [class=pilot|engineer|scientist|tourist] [level=0..5] [courage=0..1] [stupidity=0..1] [veteran] "
        "[badass] | edit name option=value... | respawn name | remove name";
    Game* const game = TheGame();
    if (game == nullptr || game->CrewRoster == nullptr || game->Parameters == nullptr) return out.fail(KSPCORE_CONSOLE_UNAVAILABLE, "no game");
    KerbalRoster& roster = *game->CrewRoster;
    KerbalOptions o;
    if (a.empty() || !ParseKerbal(a, o)) return out.fail(KSPCORE_CONSOLE_BAD_ARGS, usage);
    const bool experience = game->Parameters->CustomParams<GameParameters::AdvancedParams>().KerbalExperienceEnabled(game->Mode);

    if (a[0] == "create") {
        // ScreenKerbalCreate.cs:90 InitializeLocals: what is not given is drawn as the screen draws it
        UnityRandom& random = UnityRandom::Global();
        KSPRandom generator(random.Range(std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max()));
        const auto gender = static_cast<ProtoCrewMember::Gender>(o.gender >= 0 ? o.gender : (generator.Next(2) > 0 ? 1 : 0));
        std::string name = o.name.empty() ? CrewGenerator::GetRandomName(gender, &generator) : o.name;
        // :246 OnNameEdit: the field holds the first name, CrewGenerator.GetFullName appends the last
        if (!o.name.empty() && name.find(' ') == std::string::npos) name += " " + KerbalRoster::CrewGenerator_GetLastName().value_or("Kerman");
        const int role = generator.Next(3);
        const std::string trait = !o.trait.empty() ? o.trait : role == 1 ? KerbalRoster::engineerTrait : role == 0 ? KerbalRoster::scientistTrait : KerbalRoster::pilotTrait;
        const int drawnLevel = generator.Next(0, 6);
        const int level = !experience ? 5 : o.level >= 0 ? o.level : drawnLevel;  // :216
        const float courage = static_cast<float>(generator.NextDouble()), stupidity = static_cast<float>(generator.NextDouble());
        const bool veteran = generator.Next(100) == 0, badass = generator.Next(10) == 0;
        // :213 CheckForErrors
        int limit = std::numeric_limits<int>::max();
        if (game->Mode != Game_Modes::SANDBOX && GameVariables::Instance != nullptr)
            limit = GameVariables::Instance->GetActiveCrewLimit(ScenarioUpgradeableFacilities::GetFacilityLevel(SpaceCenterFacility::AstronautComplex));
        if (roster.Exists(name)) return out.fail(KSPCORE_CONSOLE_REFUSED, Localizer::Format("#autoLOC_901066") + " " + name);
        if (roster.GetActiveCrewCount() >= limit) return out.fail(KSPCORE_CONSOLE_REFUSED, Localizer::Format("#autoLOC_901065"));
        // :317 OnSubmitClicked
        auto p = std::make_shared<ProtoCrewMember>(ProtoCrewMember::KerbalType::Crew, name);
        p->set_rosterStatus(ProtoCrewMember::RosterStatus::Available);
        p->set_gender(gender);
        p->trait = trait;
        p->courage = o.courage >= 0.0 ? static_cast<float>(o.courage) : courage;
        p->stupidity = o.stupidity >= 0.0 ? static_cast<float>(o.stupidity) : stupidity;
        p->veteran = o.veteran >= 0 ? o.veteran != 0 : veteran;
        p->isBadass = o.badass >= 0 ? o.badass != 0 : badass;
        p->hasToured = false;
        KerbalRoster::SetExperienceLevel(*p, level);
        if (!roster.AddCrewMember(p)) return out.fail(KSPCORE_CONSOLE_FAILED, "Cannot create kerbal \"" + name + "\".");
        return out.log("created " + name);
    }

    // edit, respawn, remove: not buttons of KSP's screen
    if (a[0] != "edit" && a[0] != "respawn" && a[0] != "remove") return out.fail(KSPCORE_CONSOLE_BAD_ARGS, usage);
    KerbalRoster::PCM p = roster[o.name];
    if (p == nullptr && o.name.find(' ') == std::string::npos) p = roster[o.name + " " + KerbalRoster::CrewGenerator_GetLastName().value_or("Kerman")];
    if (p == nullptr) return out.fail(KSPCORE_CONSOLE_BAD_ARGS, "no such kerbal: " + o.name);
    const std::string name = p->name().value_or("");
    if (a[0] == "remove") {
        if (p->rosterStatus() == ProtoCrewMember::RosterStatus::Assigned) return out.fail(KSPCORE_CONSOLE_REFUSED, name + " is assigned to a vessel");
        roster.Remove(p);
        return out.log("removed " + name);
    }
    if (a[0] == "respawn") {
        const auto status = p->rosterStatus();
        if (status != ProtoCrewMember::RosterStatus::Dead && status != ProtoCrewMember::RosterStatus::Missing)
            return out.fail(KSPCORE_CONSOLE_REFUSED, name + " is neither dead nor missing");
        p->set_rosterStatus(ProtoCrewMember::RosterStatus::Available);
        return out.log("respawned " + name);
    }
    if (!o.trait.empty()) KerbalRoster::SetExperienceTrait(*p, o.trait);
    if (o.gender >= 0) p->set_gender(static_cast<ProtoCrewMember::Gender>(o.gender));
    if (o.courage >= 0.0) p->courage = static_cast<float>(o.courage);
    if (o.stupidity >= 0.0) p->stupidity = static_cast<float>(o.stupidity);
    if (o.veteran >= 0) p->veteran = o.veteran != 0;
    if (o.badass >= 0) p->isBadass = o.badass != 0;
    if (o.level >= 0) KerbalRoster::SetExperienceLevel(*p, o.level);
    out.log("edited " + name);
}

// ---- database (Screens/Database/ScreenDatabaseOverview.cs:53 ResetCounts) --------------------------------------------------------------

void DatabaseOverview(const DebugOut& out, const std::string&) {
    GameDatabase* const db = GameDatabase::Instance();
    if (db == nullptr) return out.fail(KSPCORE_CONSOLE_UNAVAILABLE, "N/A");
    const auto count = [&](const char* label, size_t n) { out.log(std::string(label) + " " + std::to_string(n)); };
    count("parts", db->GetConfigs("PART").size());
    count("props", db->GetConfigs("PROP").size());
    count("internals", db->GetConfigs("INTERNAL").size());
    count("resources", db->GetConfigs("RESOURCE").size());
    count("strings", static_cast<size_t>(Localizer::TagsLength()));
    count("models", db->databaseModel.size());
    count("textures", db->databaseTexture.size());
    count("audio", db->databaseAudio.size());
}

}  // namespace ksp::host
