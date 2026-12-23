// WP-58a: the debug console and the Alt+F12 cheats (debug_host.hpp). C# paths are relative to
// decompiled/KSP-Decompiled/Assembly-CSharp/; "Cheats/" is KSP/UI/Screens/DebugToolbar/Screens/Cheats/.
// Where the C# writes to Debug.Log the line goes to the command's output (and the core log); what the screens do with a button or a
// switch is a command here (no C# counterpart for the syntax of those).
#include "debug_host.hpp"

#include <chrono>
#include <ctime>
#include <limits>
#include <map>
#include <optional>
#include <vector>

#include "ksp/aero/lifting_surface.hpp"
#include "ksp/career/funding.hpp"
#include "ksp/career/progress.hpp"
#include "ksp/career/upgradeables.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/contracts/contract_environment.hpp"
#include "ksp/contracts/fineprint_lite.hpp"
#include "ksp/contracts/waypoints.hpp"
#include "ksp/core/cheat_options.hpp"
#include "ksp/core/log.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/editor/editor_types.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/inventory/inventory.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/modules/deployables.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/collision.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/resources/resource_flow_host.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/science/science.hpp"
#include "ksp/ship/ship_construction.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/space_center/scene_drivers.hpp"
#include "ksp/space_center/space_center.hpp"
#include "ksp/unity/random.hpp"
#include "ksp/util/ksp_util.hpp"
#include "ksp/vessel/delta_v.hpp"
#include "ksp/vessel/vessel.hpp"
#include "ksp/wheels/wheel_modules.hpp"
#include "kspcore/kspcore_debug.h"

namespace ksp::host {

using KSP::Localization::Localizer;

namespace {

struct Switch {
    const char* name;
    bool* value;
    uint32_t bit;
};

// CheatOptions.cs, as the switches of DebugToolbar.cs:460-475 and the Cheats/ screens
const Switch kSwitches[] = {
    {"unbreakablejoints", &CheatOptions::UnbreakableJoints, KSPCORE_CHEAT_UNBREAKABLE_JOINTS},
    {"nocrashdamage", &CheatOptions::NoCrashDamage, KSPCORE_CHEAT_NO_CRASH_DAMAGE},
    {"ignoremaxtemperature", &CheatOptions::IgnoreMaxTemperature, KSPCORE_CHEAT_IGNORE_MAX_TEMPERATURE},
    {"infinitepropellant", &CheatOptions::InfinitePropellant, KSPCORE_CHEAT_INFINITE_PROPELLANT},
    {"infiniteelectricity", &CheatOptions::InfiniteElectricity, KSPCORE_CHEAT_INFINITE_ELECTRICITY},
    {"pauseonvesselunpack", &CheatOptions::PauseOnVesselUnpack, KSPCORE_CHEAT_PAUSE_ON_VESSEL_UNPACK},
    {"biomesvisible", &CheatOptions::BiomesVisible, KSPCORE_CHEAT_BIOMES_VISIBLE},
    {"allowpartclipping", &CheatOptions::AllowPartClipping, KSPCORE_CHEAT_ALLOW_PART_CLIPPING},
    {"nonstrictattachment", &CheatOptions::NonStrictAttachmentOrientation, KSPCORE_CHEAT_NON_STRICT_ATTACHMENT},
    {"ignoreagencymindset", &CheatOptions::IgnoreAgencyMindsetOnContracts, KSPCORE_CHEAT_IGNORE_AGENCY_MINDSET},
    {"ignoreevaconstructionmasslimit", &CheatOptions::IgnoreEVAConstructionMassLimit, KSPCORE_CHEAT_IGNORE_EVA_CONSTRUCTION_MASS},
    {"ignorekerbalinventorylimits", &CheatOptions::IgnoreKerbalInventoryLimits, KSPCORE_CHEAT_IGNORE_KERBAL_INVENTORY_LIMITS},
    {"middleclicksetposition", &CheatOptions::MiddleMouseClickSetPosition, KSPCORE_CHEAT_MIDDLE_CLICK_SET_POSITION},
};

std::string Dbl(double v) { return dotnet::FormatDoubleG(v); }
std::string F(double v, int d) { return dotnet::FormatDoubleF(v, d); }
std::string Vec(const Vector3d& v) { return "[" + Dbl(v.x) + ", " + Dbl(v.y) + ", " + Dbl(v.z) + "]"; }

std::string Trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

// string.Split(' '): empty entries stay
std::vector<std::string> Split(const std::string& s) {
    std::vector<std::string> out(1);
    for (char c : s) {
        if (c == ' ') out.emplace_back();
        else out.back() += c;
    }
    return out;
}

// the words of our own commands
std::vector<std::string> Words(const std::string& s) {
    std::vector<std::string> out;
    for (std::string& w : Split(s))
        if (!w.empty()) out.push_back(std::move(w));
    return out;
}

std::string Lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

const char* SceneName(GameScenes s) {
    switch (s) {
        case GameScenes::LOADING: return "LOADING";
        case GameScenes::LOADINGBUFFER: return "LOADINGBUFFER";
        case GameScenes::MAINMENU: return "MAINMENU";
        case GameScenes::SETTINGS: return "SETTINGS";
        case GameScenes::CREDITS: return "CREDITS";
        case GameScenes::SPACECENTER: return "SPACECENTER";
        case GameScenes::EDITOR: return "EDITOR";
        case GameScenes::FLIGHT: return "FLIGHT";
        case GameScenes::TRACKSTATION: return "TRACKSTATION";
        default: return "?";
    }
}

const char* ModeName(Game_Modes m) {
    switch (m) {
        case Game_Modes::SANDBOX: return "SANDBOX";
        case Game_Modes::CAREER: return "CAREER";
        case Game_Modes::SCENARIO: return "SCENARIO";
        case Game_Modes::SCENARIO_NON_RESUMABLE: return "SCENARIO_NON_RESUMABLE";
        case Game_Modes::SCIENCE_SANDBOX: return "SCIENCE_SANDBOX";
        case Game_Modes::MISSION: return "MISSION";
        case Game_Modes::MISSION_BUILDER: return "MISSION_BUILDER";
    }
    return "?";
}

}  // namespace

struct DebugHost::Impl {
    DebugDeps deps;
    std::string out;
    int status = KSPCORE_CONSOLE_OK;
    bool switched = false;      // a switch was set at some time: the modules' seams are written each frame from then on
    bool setterUsed = false;    // a setter of FlightGlobals ran: its delayed calls are this host's to run
    bool unpausePending = false;
    // HackGravity (Cheats/HackGravity.cs:24-34)
    double gravityFactor = 1.0;
    bool hacked = false;
    std::map<CelestialBody*, double> originalGeeForces;
    // WP-58b (debug_screens.cpp)
    DebugPhysics physics;
    std::vector<DebugContractRow> contractRows;
    std::vector<DebugKerbalRow> kerbalRows;

    DebugOut Sink() {
        return {[this](const std::string& line) { Log(line); }, [this](int code, const std::string& line) { Fail(code, line); }};
    }
    void CmdContracts(const std::string& arg) { ContractsList(Sink(), arg); }
    void CmdContract(const std::string& arg) { ContractCommand(Sink(), arg); }
    void CmdKerbals(const std::string& arg) { KerbalsList(Sink(), arg); }
    void CmdKerbal(const std::string& arg) { KerbalCommand(Sink(), arg); }
    void CmdPhysics(const std::string& arg) { PhysicsCommand(Sink(), physics, arg); }
    void CmdDatabase(const std::string& arg) { DatabaseOverview(Sink(), arg); }

    struct Entry {
        const char* name;
        void (Impl::*run)(const std::string&);
        const char* help;
    };
    static const std::vector<Entry>& Entries();

    void Log(const std::string& line) {
        if (!out.empty()) out += '\n';
        out += line;
        log::Info(line);
    }
    void Fail(int code, const std::string& line) {
        status = code;
        Log(line);
    }
    void Message(const std::string& text) {
        Log(text);
        if (deps.screenMessage) deps.screenMessage(text, 5.0f);
    }

    Vessel* FlightVessel() {
        if (!deps.inFlight() || !FlightGlobals::ready) return nullptr;
        return FlightGlobals::ActiveVessel;
    }

    // ---- ConsoleCommands.cs ------------------------------------------------------------------------------------------------

    // :40
    void Help(const std::string& argIn) {
        std::string arg = argIn;
        const std::vector<Entry>& e = Entries();
        std::string text;
        if (arg.empty()) {
            Log("[DebugConsole]: Help is listing every available command, use \"/help command\" to learn more about each one...");
            for (size_t i = 0; i < e.size(); ++i) text += std::string("/") + e[i].name + (i + 1 != e.size() ? " " : "");
            Log(text);
            return;
        }
        if (arg[0] == '/' || arg[0] == '\\') arg = arg.substr(1);
        for (const Entry& c : e)
            if (arg == c.name) {
                Log("[DebugConsole]: Help found command \"/" + arg + "\", displaying info...");
                Log(c.help);
                return;
            }
        for (size_t j = 0; j < e.size(); ++j) {
            const std::string name = e[j].name;
            if (name.find(arg) != std::string::npos || arg.find(name) != std::string::npos) text += "/" + name + (j + 1 != e.size() ? " " : "");
        }
        if (!text.empty()) {
            Log("[DebugConsole]: Help could not find command \"/" + arg + "\", but did find these similar commands...");
            Log(text);
        } else {
            Log("[DebugConsole]: Help could not find any commands similar to \"/" + arg + "\".");
        }
    }

    // :96
    void CmdTime(const std::string&) {
        const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &now);
#else
        localtime_r(&now, &tm);
#endif
        char buf[32];
        std::strftime(buf, sizeof buf, "%I:%M:%S %p", &tm);
        const char* clock = buf[0] == '0' ? buf + 1 : buf;  // ToString("T"), en-US: h:mm:ss tt
        Log("[DebugConsole]: The current kerbal time is " + KSPUtil::PrintTimeStamp(Planetarium::GetUniversalTime()) +
            ". The current real world time is " + clock + ".");
    }

    // :101
    void Comment(const std::string& arg) {
        if (arg.empty()) Log("[DebugConsole]: Cannot print empty comment.");
        Log("+++++++++++++++++++++ RUNTIME COMMENT +++++++++++++++++++++");
        const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &now);
#else
        localtime_r(&now, &tm);
#endif
        char buf[32];
        std::strftime(buf, sizeof buf, "%I:%M:%S %p", &tm);
        Log(std::string("Time: ") + (buf[0] == '0' ? buf + 1 : buf));
        Log("Comment: " + arg);
        Log("+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++");
    }

    // :113 (the assemblies line is the .NET loader's)
    void Info(const std::string&) {
        Log("[DebugConsole] Dumping current game state information...");
        if (const Game* g = HighLogic::CurrentGame()) {
            Log("Save: " + g->Title.value_or(""));
            Log(std::string("Mode: ") + ModeName(g->Mode));
        }
        Log(std::string("Scene: ") + SceneName(HighLogic::LoadedScene()));
        if (deps.inFlight() && FlightGlobals::ActiveVessel != nullptr) {
            Vessel& v = *FlightGlobals::ActiveVessel;
            Log("Vessel: " + v.GetDisplayName());
            Log("Body: " + v.mainBody()->bodyName);
            Log("Situation: " + std::string(SituationName(v.situation)));
            Log("Latitude: " + Dbl(v.latitude));
            Log("Longitude: " + Dbl(v.longitude));
            Log("Altitude: " + Dbl(v.altitude));
        }
    }

    static const char* SituationName(Vessel::Situations s) {
        switch (s) {
            case Vessel::Situations::LANDED: return "LANDED";
            case Vessel::Situations::SPLASHED: return "SPLASHED";
            case Vessel::Situations::PRELAUNCH: return "PRELAUNCH";
            case Vessel::Situations::FLYING: return "FLYING";
            case Vessel::Situations::SUB_ORBITAL: return "SUB_ORBITAL";
            case Vessel::Situations::ORBITING: return "ORBITING";
            case Vessel::Situations::ESCAPING: return "ESCAPING";
            case Vessel::Situations::DOCKED: return "DOCKED";
        }
        return "?";
    }

    // :145 (KSPLog is not ported: no log to take a stack trace from)
    void StackTrace(const std::string&) { Fail(KSPCORE_CONSOLE_UNAVAILABLE, "[DebugConsole]: Cannot display stack trace as the log does not exist."); }

    // :157
    void Vessels(const std::string& arg) {
        if (arg.empty()) Log("[DebugConsole]: Displaying all current vessels.");
        else Log("[DebugConsole]: Searching for vessels with names matching \"" + arg + "\".");
        int num = 0;
        for (size_t i = 0; i < FlightGlobals::Vessels.size(); ++i) {
            Vessel& v = *FlightGlobals::Vessels[i];
            const std::string text = v.GetDisplayName();
            if (arg.empty() || text.find(arg) != std::string::npos || arg.find(text) != std::string::npos) {
                Log("(" + std::to_string(i) + ") " + text + ": " + Vessel::GetSituationString(v));
                ++num;
            }
        }
        if (num <= 0) Log("[DebugConsole]: No vessels found.");
    }

    // :192
    void SwitchVessel(const std::string& arg) {
        for (size_t i = 0; i < FlightGlobals::Vessels.size(); ++i) {
            Vessel* v = FlightGlobals::Vessels[i];
            if (v->GetDisplayName() != arg) continue;
            Log("[DebugConsole]: Vessel \"" + arg + "\" found. Switching to vessel.");
            if (FlightGlobals::ready && deps.inFlight()) deps.switchVessel(*v);
            else if (!deps.flyVessel || !deps.flyVessel(HighLogic::SaveFolder(), static_cast<int>(i)))
                Fail(KSPCORE_CONSOLE_FAILED, "[DebugConsole]: Cannot switch to \"" + arg + "\".");
            return;
        }
        Fail(KSPCORE_CONSOLE_UNAVAILABLE, "[DebugConsole]: Cannot switch to \"" + arg + "\" as the vessel could not be found.");
    }

    // :221
    void Waypoint(const std::string& argIn) {
        std::string arg = argIn;
        if (ScenarioCustomWaypoints::Instance == nullptr)
            return Fail(KSPCORE_CONSOLE_UNAVAILABLE,
                        "[DebugConsole]: Cannot add waypoint, the custom waypoint scenario does not exist. Try from the flight or tracking station scenes.");
        if (arg.empty()) {
            Vessel* v = FlightGlobals::ActiveVessel;
            if (!deps.inFlight() || !FlightGlobals::ready || v == nullptr)
                return Fail(KSPCORE_CONSOLE_UNAVAILABLE, "[DebugConsole]: Cannot add waypoint at current position, as there is no active vessel loaded in a flight scene.");
            arg = v->mainBody()->bodyName + " " + Dbl(v->latitude) + " " + Dbl(v->longitude) + " " + v->GetDisplayName() + " " +
                  KSPUtil::PrintDateCompact(Planetarium::GetUniversalTime(), true, true);
        }
        const std::vector<std::string> a = Split(Trim(arg));
        if (a.size() < 4) return Fail(KSPCORE_CONSOLE_BAD_ARGS, "[DebugConsole]: Not enough arguments to add a waypoint. Please see /help waypoint");
        auto w = std::make_unique<FinePrint::Waypoint>();
        w->name = "";
        for (size_t i = 0; i < a.size(); ++i) {
            if (i == 0) {
                w->celestialName = a[i];
                bool found = false;
                const std::vector<CelestialBody*>& bodies = FlightGlobals::Bodies();
                for (size_t k = bodies.size(); k-- > 0;)
                    if (Lower(bodies[k]->bodyName) == Lower(w->celestialName)) {
                        w->celestialName = bodies[k]->bodyName;
                        found = true;
                        break;
                    }
                if (!found)
                    return Fail(KSPCORE_CONSOLE_BAD_ARGS, "[DebugConsole]: Could not find celestial body \"" + w->celestialName + "\" while adding waypoint.");
            } else if (i == 1) {
                if (!dotnet::TryParseDouble(a[i], w->latitude)) return Fail(KSPCORE_CONSOLE_BAD_ARGS, "[DebugConsole]: Error parsing latitude while adding waypoint.");
            } else if (i == 2) {
                if (!dotnet::TryParseDouble(a[i], w->longitude)) return Fail(KSPCORE_CONSOLE_BAD_ARGS, "[DebugConsole]: Error parsing longitude while adding waypoint.");
            } else {
                w->name += a[i];
                if (i < a.size() - 1) w->name += " ";
            }
        }
        const std::string name = w->name;
        ScenarioCustomWaypoints::AddWaypoint(w.release());  // the scenario owns it
        Log("[DebugConsole]: Added waypoint " + name + ".");
    }

    // :301
    void Ksc(const std::string&) {
        if (SpaceCenter::Instance == nullptr) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, "[DebugConsole]: Cannot add KSC waypoint, as KSC does not currently exist.");
        Waypoint(KscWaypoint());
    }
    static std::string KscWaypoint() {
        return FlightGlobals::GetHomeBodyName() + " " + Dbl(SpaceCenter::Instance->Latitude()) + " " + Dbl(SpaceCenter::Instance->Longitude()) +
               " Kerbal Space Center";
    }

    // :312
    void Funds(const std::string& arg) {
        if (Funding::Instance == nullptr) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, "[DebugConsole]: Cannot set funds, funding scenario not available.");
        double result = 0.0;
        if (!dotnet::TryParseDouble(arg, result)) return Fail(KSPCORE_CONSOLE_BAD_ARGS, "[DebugConsole]: Cannot set funds, amount not recognized.");
        Funding::Instance->SetFunds(result, TransactionReasons::Cheating);
        Log("[DebugConsole]: Funds set to " + Dbl(result) + ".");
    }

    // :335
    void Science(const std::string& arg) {
        if (ResearchAndDevelopment::Instance == nullptr)
            return Fail(KSPCORE_CONSOLE_UNAVAILABLE, "[DebugConsole]: Cannot set science, Research and Development scenario not available.");
        float result = 0.0f;
        if (!dotnet::TryParseSingle(arg, result)) return Fail(KSPCORE_CONSOLE_BAD_ARGS, "[DebugConsole]: Cannot set science, amount not recognized.");
        ResearchAndDevelopment::Instance->SetScience(result, TransactionReasons::Cheating);
        Log("[DebugConsole]: Science set to " + dotnet::FormatSingleG(result) + ".");
    }

    // :358
    void Reputation_(const std::string& arg) {
        if (Reputation::Instance == nullptr) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, "[DebugConsole]: Cannot set reputation, reputation scenario not available.");
        float result = 0.0f;
        if (!dotnet::TryParseSingle(arg, result)) return Fail(KSPCORE_CONSOLE_BAD_ARGS, "[DebugConsole]: Cannot set reputation, amount not recognized.");
        if (result < 0.0f - Reputation::RepRange) result = 0.0f - Reputation::RepRange;
        else if (result > Reputation::RepRange) result = Reputation::RepRange;
        Reputation::Instance->SetReputation(result, TransactionReasons::Cheating);
        Log("[DebugConsole]: Reputation set to " + dotnet::FormatSingleG(result) + ".");
    }

    // :377
    void Rendezvous(const std::string& arg) {
        Vessel* av = FlightVessel();
        if (av == nullptr)
            return Fail(KSPCORE_CONSOLE_UNAVAILABLE, "[DebugConsole]: Cannot rendezvous, as there is no active vessel loaded in a flight scene.");
        const std::vector<std::string> a = Split(Trim(arg));
        if (a.size() < 7)
            return Fail(KSPCORE_CONSOLE_BAD_ARGS, "[DebugConsole]: Not enough arguments to rendezvous with a vessel. Please see /help rendezvous");
        int32_t index = 0;
        if (!dotnet::TryParseInt32(a[0], index)) return Fail(KSPCORE_CONSOLE_BAD_ARGS, "[DebugConsole]: Error parsing vessel index while rendezvousing.");
        if (index < 0 || index >= static_cast<int>(FlightGlobals::Vessels.size()))
            return Fail(KSPCORE_CONSOLE_BAD_ARGS, "[DebugConsole]: Invalid vessel index while rendezvousing.");
        Vessel* target = FlightGlobals::Vessels[static_cast<size_t>(index)];
        if (target == av) return Fail(KSPCORE_CONSOLE_REFUSED, "[DebugConsole]: Unable to rendezvous with self.");
        double n[6] = {};
        static const char* const what[6] = {"position x", "position y", "position z", "velocity x", "velocity y", "velocity z"};
        for (int i = 0; i < 6; ++i)
            if (!dotnet::TryParseDouble(a[static_cast<size_t>(i) + 1], n[i]))
                return Fail(KSPCORE_CONSOLE_BAD_ARGS, std::string("[DebugConsole]: Error parsing ") + what[i] + " while rendezvousing.");
        const Vector3d pos(n[0], n[1], n[2]), vel(n[3], n[4], n[5]);
        Log("[DebugConsole]: rendezvousing with " + target->vesselName + ", " + Vec(pos) + ", " + Vec(vel) + ".");
        setterUsed = true;
        FlightGlobals::SetShipOrbitRendezvous(target, pos, vel);
    }

    // :473
    void Targetv(const std::string& arg) {
        Vessel* av = FlightVessel();
        if (av == nullptr) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, "[DebugConsole]: Cannot target, as there is no active vessel loaded in a flight scene.");
        const std::vector<std::string> a = Split(Trim(arg));
        int32_t index = 0;
        if (!dotnet::TryParseInt32(a[0], index)) return Fail(KSPCORE_CONSOLE_BAD_ARGS, "[DebugConsole]: Error parsing vessel index while rendezvousing.");
        if (index < 0 || index >= static_cast<int>(FlightGlobals::Vessels.size()))
            return Fail(KSPCORE_CONSOLE_BAD_ARGS, "[DebugConsole]: Invalid vessel index while rendezvousing.");
        Vessel* target = FlightGlobals::Vessels[static_cast<size_t>(index)];
        if (target == av) return Fail(KSPCORE_CONSOLE_REFUSED, "[DebugConsole]: Unable to rendezvous with self.");
        Log("[DebugConsole]: targeting " + target->vesselName);
        FlightGlobals::SetVesselTarget(target);
    }

    // :527
    void Badass(const std::string&) {
        const std::string text = "That's one small step for a kerbal, one giant leap for kerbalkind";
        Log(text);
        if (deps.screenMessage) deps.screenMessage(text, 10.0f);
        if (Funding::Instance != nullptr) Funding::Instance->SetFunds(31415926.0, TransactionReasons::Cheating);
        if (ResearchAndDevelopment::Instance != nullptr) {
            ResearchAndDevelopment::Instance->SetScience(1337.0f, TransactionReasons::Cheating);
            ResearchAndDevelopment::Instance->CheatTechnology();
        }
        if (Reputation::Instance != nullptr) Reputation::Instance->SetReputation(Reputation::RepRange, TransactionReasons::Cheating);
        if (ScenarioUpgradeableFacilities::Instance != nullptr) ScenarioUpgradeableFacilities::Instance->CheatFacilities();
        if (ProgressTracking::Instance() != nullptr) ProgressTracking::Instance()->CheatEarlyProgression();
        Game* g = HighLogic::CurrentGame();
        if (g != nullptr && g->CrewRoster != nullptr) KerbalRoster::CheatExperience();
        if (g != nullptr && g->Parameters != nullptr) g->Parameters->Difficulty.AllowStockVessels = true;
        if (SpaceCenter::Instance != nullptr && ScenarioCustomWaypoints::Instance != nullptr) Waypoint(KscWaypoint());
    }

    // :566, :572 (the file is <KSP root>/settings.cfg, the folder above the saves)
    void SettingsReload(const std::string&) {
        Log("[DebugConsole]: Loading Settings.cfg");
        if (!deps.settings(false)) Fail(KSPCORE_CONSOLE_FAILED, "[DebugConsole]: settings.cfg could not be loaded.");
    }
    void SettingsWrite(const std::string&) {
        Log("[DebugConsole]: Saving settings to settings.cfg.");
        if (!deps.settings(true)) Fail(KSPCORE_CONSOLE_FAILED, "[DebugConsole]: settings.cfg could not be written.");
    }

    // ---- the Alt+F12 switches -----------------------------------------------------------------------------------------------

    void Cheat(const std::string& arg) {
        const std::vector<std::string> a = Words(arg);
        if (a.empty()) {
            for (const Switch& s : kSwitches) Log(std::string(s.name) + " " + (*s.value ? "on" : "off"));
            return;
        }
        for (const Switch& s : kSwitches) {
            if (Lower(a[0]) != s.name) continue;
            if (a.size() > 2 || (a.size() == 2 && a[1] != "on" && a[1] != "off"))
                return Fail(KSPCORE_CONSOLE_BAD_ARGS, "usage: /cheat name [on|off]");
            *s.value = a.size() == 2 ? a[1] == "on" : !*s.value;
            switched = true;
            Apply();
            Log(std::string(s.name) + " " + (*s.value ? "on" : "off"));
            return;
        }
        Fail(KSPCORE_CONSOLE_BAD_ARGS, "no such cheat: " + a[0] + " (/cheat lists them)");
    }

    // the switches into the seams of the modules that have one; the others read CheatOptions themselves
    void Apply() {
        ResourceFlowEnvironment::InfinitePropellant = CheatOptions::InfinitePropellant;
        ResourceFlowEnvironment::InfiniteElectricity = CheatOptions::InfiniteElectricity;
        PartContactEnvironment::noCrashDamage = CheatOptions::NoCrashDamage;
        DeployablesEnvironment::noCrashDamage = CheatOptions::NoCrashDamage;
        WheelModuleEnvironment::noCrashDamage = CheatOptions::NoCrashDamage;
        Contracts::ContractsEnvironment::Current().ignoreAgencyMindsetOnContracts = CheatOptions::IgnoreAgencyMindsetOnContracts;
        EditorEnvironment::Current().allowPartClipping = CheatOptions::AllowPartClipping;
        EditorEnvironment::Current().nonStrictAttachmentOrientation = CheatOptions::NonStrictAttachmentOrientation;
        InventoryEnvironment::IgnoreEVAConstructionMassLimit = CheatOptions::IgnoreEVAConstructionMassLimit;
        InventoryEnvironment::IgnoreKerbalInventoryLimits = CheatOptions::IgnoreKerbalInventoryLimits;
    }

    // ---- set orbit, rendezvous, set position (Cheats/SetOrbit.cs, Cheats/SetPosition.cs) ------------------------------------

    static int BodyIndex(const std::string& name) {
        const std::vector<CelestialBody*>& b = FlightGlobals::Bodies();
        int32_t i = 0;
        if (dotnet::TryParseInt32(name, i)) return i >= 0 && i < static_cast<int>(b.size()) ? i : -1;
        for (size_t k = 0; k < b.size(); ++k)
            if (Lower(b[k]->bodyName) == Lower(name)) return static_cast<int>(k);
        return -1;
    }

    static bool TakeWord(std::vector<std::string>& a, const char* word) {
        for (size_t i = 0; i < a.size(); ++i)
            if (Lower(a[i]) == word) {
                a.erase(a.begin() + static_cast<std::ptrdiff_t>(i));
                return true;
            }
        return false;
    }

    static constexpr double kSafetyEnvelope = 1.025;  // SetOrbit.cs:53

    // SetOrbit.cs:131 OnSetOrbitClick, :142 CheckForErrors
    void SetOrbit(const std::string& arg) {
        if (FlightVessel() == nullptr) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, Localizer::Format("#autoLOC_6001899"));
        std::vector<std::string> a = Words(arg);
        const bool force = TakeWord(a, "force");
        double n[6];
        const char* const usage = "usage: /setorbit body sma ecc inc lan lpe mna [force]";
        if (a.size() != 7) return Fail(KSPCORE_CONSOLE_BAD_ARGS, usage);
        const int body = BodyIndex(a[0]);
        if (body < 0) return Fail(KSPCORE_CONSOLE_BAD_ARGS, "no such body: " + a[0]);
        for (int i = 0; i < 6; ++i)
            if (!dotnet::TryParseDouble(a[static_cast<size_t>(i) + 1], n[i])) return Fail(KSPCORE_CONSOLE_BAD_ARGS, usage);
        const double sma = n[0], ecc = n[1], inc = n[2], lan = n[3], lpe = n[4], mna = n[5];
        if (ecc == 1.0) return Fail(KSPCORE_CONSOLE_REFUSED, Localizer::Format("#autoLOC_6001900"));
        if (ecc < 0.0) return Fail(KSPCORE_CONSOLE_REFUSED, Localizer::Format("#autoLOC_6001902"));
        if (!force) {
            // CelestialBody.minOrbitalDistance is set from this in CelestialBody.Start (CelestialBody.cs:384); the port's bodies do not hold it
            const double low = Contracts::Lite::CelestialUtilities::GetMinimumOrbitalDistance(FlightGlobals::Bodies()[static_cast<size_t>(body)], 1.0f) * kSafetyEnvelope;
            if ((1.0 - ecc) * sma < low)
                return Fail(KSPCORE_CONSOLE_REFUSED, Localizer::Format("#autoLOC_6001901") + " sma >= " + Dbl(dotnet::Math::Ceiling(low / (1.0 - ecc))));
            if (inc > 180.0) return Fail(KSPCORE_CONSOLE_REFUSED, Localizer::Format("#autoLOC_6001903"));
            if (inc < -180.0) return Fail(KSPCORE_CONSOLE_REFUSED, Localizer::Format("#autoLOC_6001904"));
            const double infinity = std::numeric_limits<double>::infinity();  // double.IsInfinity
            if (sma == infinity || sma == -infinity) return Fail(KSPCORE_CONSOLE_REFUSED, Localizer::Format("#autoLOC_6001905"));
        }
        setterUsed = true;
        FlightGlobals::SetShipOrbit(body, ecc, sma, inc, lan, mna, lpe, 0.0);
        Log("orbit set about " + FlightGlobals::Bodies()[static_cast<size_t>(body)]->bodyName);
    }

    // SetOrbit.cs:200 OnRendezvousClick: a point `distance` from the target in a random direction, at its velocity
    void SetRendezvous(const std::string& arg) {
        Vessel* av = FlightVessel();
        if (av == nullptr) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, Localizer::Format("#autoLOC_6001899"));
        const std::vector<std::string> a = Words(arg);
        float distance = 250.0f;  // rendezvousDistance (:55)
        int32_t index = 0;
        if (a.empty() || a.size() > 2 || !dotnet::TryParseInt32(a[0], index) || (a.size() == 2 && !dotnet::TryParseSingle(a[1], distance)))
            return Fail(KSPCORE_CONSOLE_BAD_ARGS, "usage: /setrendezvous vesselindex [distance]");
        if (index < 0 || index >= static_cast<int>(FlightGlobals::Vessels.size())) return Fail(KSPCORE_CONSOLE_REFUSED, Localizer::Format("#autoLOC_6001906"));
        Vessel* target = FlightGlobals::Vessels[static_cast<size_t>(index)];
        std::string text;
        if (target == av) text += Localizer::Format("#autoLOC_6001907");
        if (target->situation != Vessel::Situations::ORBITING && target->situation != Vessel::Situations::ESCAPING)
            text += Localizer::Format("#autoLOC_6001908");
        if (!text.empty()) return Fail(KSPCORE_CONSOLE_REFUSED, text);
        Message(Localizer::Format("#autoLOC_6001909", {dotnet::FormatSingleG(distance), target->GetDisplayName()}));
        const Vector3f vector = UnityRandom::Global().onUnitSphere() * distance;
        setterUsed = true;
        FlightGlobals::SetShipOrbitRendezvous(target, Vector3d(vector), Vector3d());
    }

    // SetPosition.cs:265 OnSetPositionClick, :206 CheckForErrors
    void SetPosition(const std::string& arg) {
        Vessel* av = FlightVessel();
        if (av == nullptr || av->state == Vessel::State::DEAD) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, Localizer::Format("#autoLOC_6001899"));
        std::vector<std::string> a = Words(arg);
        const char* const usage = "usage: /setposition body lat lon alt [pitch [heading]] [asl] [ease] [easemultiplier=x] [force]";
        const bool force = TakeWord(a, "force"), asl = TakeWord(a, "asl"), ease = TakeWord(a, "ease");
        float multiplier = 1.0f;
        for (size_t i = 0; i < a.size(); ++i)
            if (Lower(a[i]).rfind("easemultiplier=", 0) == 0) {
                if (!dotnet::TryParseSingle(a[i].substr(15), multiplier)) return Fail(KSPCORE_CONSOLE_BAD_ARGS, usage);
                a.erase(a.begin() + static_cast<std::ptrdiff_t>(i));
                break;
            }
        if (a.size() < 4 || a.size() > 6) return Fail(KSPCORE_CONSOLE_BAD_ARGS, usage);
        const int body = BodyIndex(a[0]);
        if (body < 0) return Fail(KSPCORE_CONSOLE_BAD_ARGS, "no such body: " + a[0]);
        double n[5] = {};
        for (size_t i = 1; i < a.size(); ++i)
            if (!dotnet::TryParseDouble(a[i], n[i - 1])) return Fail(KSPCORE_CONSOLE_BAD_ARGS, usage);
        const double latitude = n[0], longitude = n[1];
        // FormatValues (:352): altitude, pitch and heading to two decimals
        const double altitude = dotnet::Math::Round(n[2], 2, dotnet::MidpointRounding::ToEven), pitch = dotnet::Math::Round(n[3], 2, dotnet::MidpointRounding::ToEven), heading = dotnet::Math::Round(n[4], 2, dotnet::MidpointRounding::ToEven);
        if (!force) {
            // GetSugestedAltitude (:333); vessel.vesselSize is ShipConstruction.CalculateCraftSize of its parts
            const Vector3f size = ShipConstruction::CalculateCraftSize(av->parts, av->rootPart);
            const float largest = size.x > size.y ? (size.x > size.z ? size.x : size.z) : (size.y > size.z ? size.y : size.z);
            const double suggested = dotnet::Math::Round(static_cast<double>(largest), 2, dotnet::MidpointRounding::ToEven) * 0.5 + 5.0;
            if (altitude < suggested)
                return Fail(KSPCORE_CONSOLE_REFUSED,
                            Localizer::Format("#autoLOC_6006032", {F(size.x, 2), F(size.y, 2), F(size.z, 2), F(suggested, 2)}) + " alt >= " +
                                Dbl(suggested < 30.0 ? suggested : 30.0));
            const char* error = latitude > 90.0 ? "#autoLOC_8003379" : latitude < -90.0 ? "#autoLOC_8003380"
                              : longitude > 180.0 ? "#autoLOC_8003381" : longitude < -180.0 ? "#autoLOC_8003382"
                              : pitch > 180.0 ? "#autoLOC_6006028" : pitch < -180.0 ? "#autoLOC_6006029"
                              : heading > 360.0 ? "#autoLOC_6006023" : heading < -360.0 ? "#autoLOC_6006024" : nullptr;
            if (error != nullptr) return Fail(KSPCORE_CONSOLE_REFUSED, Localizer::Format(error));
        }
        if (deps.exitMapView) deps.exitMapView();
        // CelestialBody.bodyTransform.up, which SetVesselPosition's heading reads; the port's body data has no transform
        CelestialBody* b = FlightGlobals::Bodies()[static_cast<size_t>(body)];
        const Vector3d transformUp = b->transformUp;
        b->transformUp = b->rotation * Vector3d::up();
        setterUsed = true;
        FlightGlobals::SetVesselPosition(body, latitude, longitude, altitude, pitch, heading, asl, ease, static_cast<double>(multiplier));
        b->transformUp = transformUp;
        unpausePending = FlightDriver::Pause();
        Log("position set on " + b->bodyName);
    }

    // SetPosition.cs:358 DisableActiveVesselEaseIn
    void EaseOff(const std::string&) {
        Vessel* av = FlightVessel();
        if (av == nullptr) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, Localizer::Format("#autoLOC_6001899"));
        FlightGlobals::ToggleVesselEaseIn(av, false);
        Log("ease in off");
    }

    // ---- Cheats/HackGravity.cs ---------------------------------------------------------------------------------------------

    // :121 CreateOriginalGeeForces
    void CreateOriginalGeeForces() {
        if (originalGeeForces.size() == FlightGlobals::Bodies().size()) return;
        originalGeeForces.clear();
        for (CelestialBody* b : FlightGlobals::Bodies()) originalGeeForces[b] = b->GeeASL;
    }
    // :147 SetGravityFactor
    void SetGravityFactor(double factor) {
        for (CelestialBody* b : FlightGlobals::Bodies()) b->GeeASL = originalGeeForces[b] * factor;
        gravityFactor = factor;
    }
    void Gravity(const std::string& arg) {
        const std::vector<std::string> a = Words(arg);
        if (FlightGlobals::Bodies().empty()) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, "no celestial bodies");
        CreateOriginalGeeForces();
        float value = 0.0f;
        if (a.size() == 1 && Lower(a[0]) == "off") {  // OnToggleChanged(false) (:83): SetHack(false) goes back to 1
            if (hacked) {
                SetGravityFactor(1.0);
                hacked = false;
            }
        } else if (a.size() == 1 && Lower(a[0]) == "reset") {  // OnResetClick (:103)
            SetGravityFactor(1.0);
        } else if (a.size() == 1 && (Lower(a[0]) == "on" || dotnet::TryParseSingle(a[0], value))) {
            if (Lower(a[0]) == "on") value = static_cast<float>(gravityFactor);
            // the slider's range (:30-32)
            value = value < 0.01f ? 0.01f : value > 10.0f ? 10.0f : value;
            SetGravityFactor(static_cast<double>(value));
            hacked = true;
        } else if (!a.empty()) {
            return Fail(KSPCORE_CONSOLE_BAD_ARGS, "usage: /hackgravity [on|off|reset|factor 0.01..10]");
        }
        Log(std::string("hack gravity ") + (hacked ? "on" : "off") + ", factor " + F(gravityFactor, 2));
    }

    // ---- Cheats/CheatsCareer.cs, Cheats/MaxProgression.cs ------------------------------------------------------------------

    bool Amount(const std::string& arg, double& amount) {
        if (dotnet::TryParseDouble(arg, amount)) return true;
        Fail(KSPCORE_CONSOLE_BAD_ARGS, "amount not recognized");
        return false;
    }
    // CheatsCareer.cs:196-233
    void AddFunds(const std::string& arg) {
        double v = 0.0;
        if (Funding::Instance == nullptr) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, "N/A: no funding in this scene or game mode");
        if (!Amount(arg, v)) return;
        Funding::Instance->AddFunds(v, TransactionReasons::Cheating);
        Log("funds " + F(Funding::Instance->Funds(), 2));
    }
    // CheatsCareer.cs:270-303
    void AddScience(const std::string& arg) {
        double v = 0.0;
        if (ResearchAndDevelopment::Instance == nullptr) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, "N/A: no science in this scene or game mode");
        if (!Amount(arg, v)) return;
        ResearchAndDevelopment::Instance->CheatAddScience(static_cast<float>(v));
        Log("science " + F(ResearchAndDevelopment::Instance->Science(), 2));
    }
    // CheatsCareer.cs:340-373
    void AddReputation(const std::string& arg) {
        double v = 0.0;
        if (Reputation::Instance == nullptr) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, "N/A: no reputation in this scene or game mode");
        if (!Amount(arg, v)) return;
        Reputation::Instance->AddReputation(static_cast<float>(v), TransactionReasons::Cheating);
        Log("reputation " + F(Reputation::Instance->reputation(), 2));
    }
    // CheatsCareer.cs:383
    void MaxTech(const std::string&) {
        if (ResearchAndDevelopment::Instance == nullptr) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, "N/A: no research and development in this scene or game mode");
        ResearchAndDevelopment::Instance->CheatTechnology();
        Message(Localizer::Format("#autoLOC_6001911"));
    }
    // CheatsCareer.cs:400
    void MaxFacilities(const std::string&) {
        const Game* g = HighLogic::CurrentGame();
        if (g == nullptr || g->Mode != Game_Modes::CAREER || ScenarioUpgradeableFacilities::Instance == nullptr)
            return Fail(KSPCORE_CONSOLE_UNAVAILABLE, "N/A: facilities are upgraded in a career game only, in a scene that has them");
        ScenarioUpgradeableFacilities::Instance->CheatFacilities();
        Message(Localizer::Format("#autoLOC_6001912"));
    }
    // CheatsCareer.cs:418 (the button is active under :191's condition)
    void MaxXP(const std::string&) {
        const Game* g = HighLogic::CurrentGame();
        if (g == nullptr || g->Parameters == nullptr || g->CrewRoster == nullptr ||
            !g->Parameters->CustomParams<GameParameters::AdvancedParams>().KerbalExperienceEnabled(g->Mode) || FlightGlobals::Bodies().empty())
            return Fail(KSPCORE_CONSOLE_UNAVAILABLE, "N/A: kerbal experience is not enabled here");
        KerbalRoster::CheatExperience();
        Message(Localizer::Format("#autoLOC_6001913"));
    }
    // MaxProgression.cs:8 (left click)
    void MaxProgress(const std::string&) {
        if (ProgressTracking::Instance() == nullptr) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, "N/A: no progress tracking in this scene");
        ProgressTracking::Instance()->CheatProgression();
        Message(Localizer::Format("#autoLOC_6001915"));
    }
    // MaxProgression.cs:8 (right click)
    void EarlyProgress(const std::string&) {
        if (ProgressTracking::Instance() == nullptr) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, "N/A: no progress tracking in this scene");
        ProgressTracking::Instance()->CheatEarlyProgression();
        Message(Localizer::Format("#autoLOC_6001914", {FlightGlobals::GetHomeBody()->displayName()}));
    }
    // CheatsCareer.cs:428 FixRepairableParts, :480 IsVesselWithinRange
    void FixParts(const std::string&) {
        Vessel* av = FlightVessel();
        if (av == nullptr) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, Localizer::Format("#autoLOC_6001899"));
        int fixed = 0;
        for (Vessel* v : FlightGlobals::VesselsLoaded) {
            if (!(GameSettings::EVA_CONSTRUCTION_RANGE > static_cast<float>(Vector3d::Distance(av->GetWorldPos3D(), v->GetWorldPos3D())))) continue;
            for (Part* p : v->parts)
                for (size_t i = 0; i < p->Modules().Count(); ++i) {
                    PartModule* m = p->Modules().GetModule(i);
                    if (auto* d = dynamic_cast<ModuleDeployablePart*>(m)) {
                        if (d->deployState() == ModuleDeployablePart::DeployState::BROKEN) {
                            d->CheatRepair();
                            ++fixed;
                        }
                    } else if (auto* w = dynamic_cast<ModuleWheels::ModuleWheelDamage*>(m)) {
                        if (w->Get<bool>("isDamaged")) ++fixed;
                        w->SetDamaged(false);
                    }
                }
        }
        Message("FixRepairableParts...");
        Log(std::to_string(fixed) + " broken or damaged modules repaired");
    }

    // ---- read-only figures (KSP/UI/Screens/DebugToolbar/Screens/Debug) ------------------------------------------------------

    // ScreenVesselMassInfo.cs:128 UpdateList, ScreenVesselMassPartInfo.cs UpdateData
    void VesselMass(const std::string&) {
        Vessel* av = FlightVessel();
        if (av == nullptr) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, Localizer::Format("#autoLOC_901099"));
        Log(av->vesselName + " " + F(static_cast<double>(av->GetTotalMass()), 3) + " t");
        Log("part\tstage\tprefab\tresource\tinventory\tkerbal\tkerbalresource\tkerbalinventory\ttotal");
        for (const Part* p : av->parts) {
            Log((p->partInfo != nullptr ? p->partInfo->title : std::string()) + "\t" + std::to_string(p->fields.stageOffset) + "\t" +
                F(p->fields.prefabMass, 3) + "\t" + F(p->fields.resourceMass, 3) + "\t" + F(p->inventoryMass, 3) + "\t" + F(p->kerbalMass, 3) + "\t" +
                F(p->kerbalResourceMass, 3) + "\t" + F(p->kerbalInventoryMass, 3) + "\t" + F(p->fields.mass + p->fields.resourceMass, 3));
        }
    }

    // ScreenFlightInfo.cs:60 Update
    void FlightInfo(const std::string&) {
        Vessel* av = FlightVessel();
        if (av == nullptr) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, Localizer::Format("#autoLOC_901099"));
        CelestialBody* body = av->mainBody();
        Log("vessel: " + av->GetDisplayName());
        Log("latitude: " + F(av->latitude, 6));
        Log("longitude: " + F(av->longitude, 6));
        Log("altitude: " + F(av->altitude, 2));
        Log("radar altitude: " + F(av->radarAltitude, 2));
        if (!av->displaylandedAt.empty()) {
            Log("biome: " + Localizer::Format(av->displaylandedAt));
        } else {
            const std::string tag = av->landedAt.empty() ? ScienceUtil::GetExperimentBiome(*body, av->latitude, av->longitude)
                                                         : Vessel::GetLandedAtString(av->landedAt);
            Log("biome: " + ScienceUtil::GetBiomedisplayName(body, tag));
        }
        Log("UT: " + F(Planetarium::GetUniversalTime(), 3));
        CelestialBody* current = FlightGlobals::currentMainBody;
        if (current != nullptr) {
            Log("reference body: " + current->bodyName);
            Log(std::string("frame: ") + Localizer::Format(current->rotates && current->inverseRotation ? "#autoLOC_901100" : "#autoLOC_901101"));
        }
        Log("slope angle: " + dotnet::FormatSingleG(av->GroundLevelAngle()));
    }

    // ScreenDeltaVInfo.cs, ScreenDeltaVStageInfo.cs
    void DeltaV(const std::string&) {
        VesselDeltaV* d = deps.deltaV ? deps.deltaV() : nullptr;
        if (d == nullptr) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, Localizer::Format("#autoLOC_901095"));
        const std::vector<DeltaVStageInfoPtr> stages = d->OperatingStageInfo();
        Log("stages: " + std::to_string(stages.size()) + "  delta-v vac " + F(d->TotalDeltaVVac(), 2) + "  asl " + F(d->TotalDeltaVASL(), 2) +
            "  actual " + F(d->TotalDeltaVActual(), 2) + "  burn time " + KSPUtil::dateTimeFormatter().PrintTimeCompact(d->TotalBurnTime(), false));
        Log("stage\tstartmass\tdrymass\tfuelmass\tendmass\tburntime\tisp vac/asl/actual\tthrust vac/asl/actual\ttwr vac/asl/actual\tdv vac/asl/actual");
        for (const DeltaVStageInfoPtr& s : stages) {
            Log(std::to_string(s->stage) + "\t" + F(s->startMass, 3) + "\t" + F(s->dryMass, 3) + "\t" + F(s->fuelMass, 3) + "\t" + F(s->endMass, 3) + "\t" +
                KSPUtil::dateTimeFormatter().PrintTimeCompact(s->stageBurnTime, false) + "\t" + F(s->ispVac, 2) + "/" + F(s->ispASL, 2) + "/" +
                F(s->ispActual, 2) + "\t" + F(s->thrustVac, 2) + "/" + F(s->thrustASL, 2) + "/" + F(s->thrustActual, 2) + "\t" + F(s->TWRVac, 2) + "/" +
                F(s->TWRASL, 2) + "/" + F(s->TWRActual, 2) + "\t" + F(s->deltaVinVac, 2) + "/" + F(s->deltaVatASL, 2) + "/" + F(s->deltaVActual, 2));
        }
    }

    // the part fields the thermal screen's debug data shows (ScreenThermal.cs "dataActionMenus")
    void Thermal(const std::string&) {
        Vessel* av = FlightVessel();
        if (av == nullptr) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, Localizer::Format("#autoLOC_901099"));
        Log("part\ttemperature\tmax\tskin\tskinmax\tconvection flux\tinternal flux");
        for (const Part* p : av->parts) {
            Log((p->partInfo != nullptr ? p->partInfo->title : std::string()) + "\t" + F(p->fields.temperature, 2) + "\t" + F(p->fields.maxTemp, 0) + "\t" +
                F(p->fields.skinTemperature, 2) + "\t" + F(p->fields.skinMaxTemp, 0) + "\t" + F(p->fields.thermalConvectionFlux, 3) + "\t" +
                F(p->fields.thermalInternalFlux, 3));
        }
    }

    // the drag and lift figures of the parts (ScreenAero.cs shows them on the parts)
    void Aero(const std::string&) {
        Vessel* av = FlightVessel();
        if (av == nullptr) return Fail(KSPCORE_CONSOLE_UNAVAILABLE, Localizer::Format("#autoLOC_901099"));
        Log("part\tmach\tdynamic pressure kPa\tdrag scalar\tbody lift scalar\tlifting surface lift\tlifting surface drag");
        for (Part* p : av->parts) {
            float lift = 0.0f, drag = 0.0f;
            bool surface = false;
            for (size_t i = 0; i < p->Modules().Count(); ++i)
                if (auto* s = dynamic_cast<ModuleLiftingSurface*>(p->Modules().GetModule(i))) {
                    surface = true;
                    lift += s->Get<float>("liftScalar");
                    drag += s->Get<float>("dragScalar");
                }
            Log((p->partInfo != nullptr ? p->partInfo->title : std::string()) + "\t" + F(p->fields.machNumber, 3) + "\t" +
                F(p->fields.dynamicPressurekPa, 3) + "\t" + F(p->fields.dragScalar, 3) + "\t" + F(p->fields.bodyLiftScalar, 3) + "\t" +
                (surface ? F(lift, 3) + "\t" + F(drag, 3) : std::string("-\t-")));
        }
    }
};

// The command list: ConsoleCommands.cs:15 AddStockCommands (names, order and help texts), then the Alt+F12 screens' functions
const std::vector<DebugHost::Impl::Entry>& DebugHost::Impl::Entries() {
    static const std::vector<Entry> e = {
        {"help", &Impl::Help, "Shows all commands available, and help information for each one."},
        {"time", &Impl::CmdTime, "Shows the current time in both real world and kerbal variants."},
        {"comment", &Impl::Comment, "Allows the player to brand his log with a comment that will be very visible to modders or developers reading it. Example: \"/comment KSP is great!\""},
        {"info", &Impl::Info, "Dumps a great deal of information about the current state of the game, which is helpful for debugging."},
        {"stacktrace", &Impl::StackTrace, "Prints a stack trace for the last error or exception."},
        {"vessels", &Impl::Vessels, "Flexibly searches for vessels by name and displays their status. No name will display all vessels. Example: \"/vessels Mun Satellite Alpha\""},
        {"switch", &Impl::SwitchVessel, "Switches current vessel to the first vessel found with the exact name given. Example: \"/switch Duna Outpost Delta\""},
        {"waypoint", &Impl::Waypoint, "Adds a custom waypoint to the game. Pass a position, or pass nothing to tag current position in flight. Usage: \"/waypoint\" or \"/waypoint Kerbin 52.8 22.5 My Waypoint Name\""},
        {"ksc", &Impl::Ksc, "Shortcut to add a custom waypoint to the space center. Usage: \"/ksc\""},
        {"funds", &Impl::Funds, "Sets the amount of funds available in your game. Example: \"/funds 1000000\""},
        {"science", &Impl::Science, "Sets the amount of science available in your game. Example: \"/science 2500\""},
        {"reputation", &Impl::Reputation_, "Sets the amount of reputation available in your game. Example: \"/reputation 1000\""},
        {"rendezvous", &Impl::Rendezvous, "Rendezvous with a vessel. Pass a vessel index, relative position and relative velocity. Usage: \"/rendezvous  vslidx posx posy posz velx vely velz\""},
        {"targetv", &Impl::Targetv, "Target a vessel. Pass a vessel index. Usage: \"/targetv  vslidx\""},
        {"b4d455", &Impl::Badass, "Makes all of your wildest dreams come true."},
        {"settingsload", &Impl::SettingsReload, "Reload the game settings from the settings.cfg."},
        {"settingssave", &Impl::SettingsWrite, "Force a write of the settings.cfg."},
        {"cheat", &Impl::Cheat, "The switches of the cheat screen. \"/cheat\" lists them, \"/cheat infinitepropellant [on|off]\" sets one."},
        {"setorbit", &Impl::SetOrbit, "Puts the active vessel on an orbit. Usage: \"/setorbit Mun 250000 0 0 0 0 0 [force]\" (body sma ecc inc lan lpe mna; metres, degrees, radians for mna)."},
        {"setrendezvous", &Impl::SetRendezvous, "Puts the active vessel near an orbiting vessel. Usage: \"/setrendezvous vslidx [distance]\""},
        {"setposition", &Impl::SetPosition, "Puts the active vessel over a place. Usage: \"/setposition Kerbin -0.1 -74.6 500 [pitch heading] [asl] [ease] [easemultiplier=x] [force]\""},
        {"easeoff", &Impl::EaseOff, "Ends the ease in to the surface of a set position."},
        {"hackgravity", &Impl::Gravity, "Multiplies the gravity of every body. Usage: \"/hackgravity 0.5\", \"/hackgravity off\""},
        {"addfunds", &Impl::AddFunds, "Adds funds (negative takes them). Example: \"/addfunds 100000\""},
        {"addscience", &Impl::AddScience, "Adds science. Example: \"/addscience 100\""},
        {"addreputation", &Impl::AddReputation, "Adds reputation, through the reputation curve. Example: \"/addreputation 100\""},
        {"maxtech", &Impl::MaxTech, "Unlocks the whole technology tree."},
        {"maxfacilities", &Impl::MaxFacilities, "Upgrades every space center facility to its highest level (career)."},
        {"maxxp", &Impl::MaxXP, "Gives every kerbal the highest experience."},
        {"maxprogress", &Impl::MaxProgress, "Completes all progress milestones."},
        {"earlyprogress", &Impl::EarlyProgress, "Completes the early progress milestones of the home body."},
        {"fixparts", &Impl::FixParts, "Repairs broken panels, gear and wheels of the vessels within construction range."},
        {"vesselmass", &Impl::VesselMass, "Mass of the active vessel and of its parts."},
        {"flightinfo", &Impl::FlightInfo, "Position, biome, reference body and frame of the active vessel."},
        {"deltav", &Impl::DeltaV, "Delta-v, masses, thrust and burn time by stage."},
        {"thermal", &Impl::Thermal, "Temperatures and heat fluxes of the parts."},
        {"aero", &Impl::Aero, "Drag and lift figures of the parts."},
        {"contracts", &Impl::CmdContracts, "The current and finished contracts, with their indices."},
        {"contract", &Impl::CmdContract, "The contract screens. Usage: \"/contract types\", \"/contract add ExplorationContract trivial\", \"/contract accept 0\" (complete, decline, cancel, remove), \"/contract regenerate\" (resetweights, clearcurrent, clearfinished)."},
        {"kerbals", &Impl::CmdKerbals, "The roster: name, trait, type, level, experience, status."},
        {"kerbal", &Impl::CmdKerbal, "Creates, edits, respawns or removes a kerbal. Usage: \"/kerbal create Bob class=pilot level=3\", \"/kerbal edit Bob courage=1\", \"/kerbal respawn Bob\""},
        {"physics", &Impl::CmdPhysics, "The physics globals of the drag, aero and thermal screens. Usage: \"/physics\", \"/physics set DragMultiplier 4\", \"/physics reset\""},
        {"database", &Impl::CmdDatabase, "Counts of the game database."},
    };
    return e;
}

DebugHost::DebugHost(DebugDeps deps) : impl_(std::make_unique<Impl>()) { impl_->deps = std::move(deps); }

// the switches are the process's: they end with the host that set them
DebugHost::~DebugHost() {
    if (impl_->hacked) impl_->SetGravityFactor(1.0);
    impl_->physics.Reset();
    if (impl_->switched) {
        CheatOptions::Reset();
        impl_->Apply();
    }
}

// What DebugScreenConsole.cs:145 SubmitCommand and :274 ParseInputString do with a line. The "/" is optional here.
int DebugHost::Execute(const std::string& line) {
    Impl& im = *impl_;
    im.out.clear();
    im.status = KSPCORE_CONSOLE_OK;
    std::string s = line;
    const char slash = !s.empty() && (s[0] == '/' || s[0] == '\\') ? s[0] : '/';
    if (!s.empty() && (s[0] == '/' || s[0] == '\\')) s = s.substr(1);
    const std::string t = Trim(s);
    const size_t space = t.find(' ');
    const std::string name = space == std::string::npos ? t : Trim(t.substr(0, space));
    const std::string arg = space == std::string::npos ? std::string() : Trim(t.substr(space));
    for (const Impl::Entry& e : Impl::Entries())
        if (name == e.name) {
            try {
                (im.*e.run)(arg);
            } catch (const std::exception& ex) {
                im.Fail(KSPCORE_CONSOLE_FAILED, std::string("[DebugConsole]: /") + e.name + " failed: " + ex.what());
                throw;
            }
            return im.status;
        }
    if (!t.empty())
        im.Fail(KSPCORE_CONSOLE_UNKNOWN, std::string("[DebugConsole]: Command ") + slash + "\"" + s + "\" was not recognized. Please use " + slash +
                                             "help for a full list of commands.");
    return im.status;
}

const std::string& DebugHost::Output() const { return impl_->out; }

std::vector<DebugValue> DebugHost::Values() const {
    std::vector<DebugValue> out;
    for (const Switch& s : kSwitches) out.push_back({"cheat", s.name, true, *s.value ? 1.0 : 0.0, 0.0});
    out.push_back({"gravity", "hack", true, impl_->hacked ? 1.0 : 0.0, 0.0});
    out.push_back({"gravity", "factor", false, impl_->gravityFactor, 1.0});
    if (PhysicsGlobals::Instance() != nullptr)
        for (const DebugPhysicsGlobal& g : DebugPhysicsGlobals())
            out.push_back({"physics", g.name, g.isSwitch, g.get(), impl_->physics.Original(g)});
    return out;
}

int DebugHost::SetValue(const std::string& group, const std::string& name, double value) {
    if (group == "cheat") return Execute("cheat " + name + (value != 0.0 ? " on" : " off"));
    if (group == "gravity" && name == "hack") return Execute(value != 0.0 ? "hackgravity on" : "hackgravity off");
    if (group == "gravity" && name == "factor") return Execute("hackgravity " + dotnet::FormatDoubleR(value));
    Impl& im = *impl_;
    im.out.clear();
    im.status = KSPCORE_CONSOLE_OK;
    if (group != "physics" || !im.physics.Set(name, value)) im.Fail(KSPCORE_CONSOLE_BAD_ARGS, "no such value: " + group + " " + name);
    return im.status;
}

const std::vector<DebugContractRow>& DebugHost::Contracts() { return impl_->contractRows = DebugContracts(); }
const std::vector<DebugKerbalRow>& DebugHost::Kerbals() { return impl_->kerbalRows = DebugKerbals(); }

size_t DebugHost::CommandCount() { return Impl::Entries().size(); }

DebugCommandInfo DebugHost::Command(size_t i) {
    const Impl::Entry& e = Impl::Entries().at(i);
    return {e.name, e.help};
}

uint32_t DebugHost::Cheats() {
    uint32_t bits = 0;
    for (const Switch& s : kSwitches)
        if (*s.value) bits |= s.bit;
    return bits;
}

// the pending Invoke calls of a scene end with it (Time.time starts over with the next one)
void DebugHost::SceneStarted() {
    Impl& im = *impl_;
    if (im.setterUsed) FlightGlobals::RunDelayedCalls(std::numeric_limits<float>::infinity());
    im.setterUsed = im.unpausePending = false;
    if (im.switched) im.Apply();
}

void DebugHost::Frame() {
    Impl& im = *impl_;
    if (im.switched) im.Apply();
    if (im.setterUsed) {
        FlightGlobals::RunDelayedCalls(Time::time);  // Invoke("disableOverride", 2f) of PrepForOrbitSet
        if (im.unpausePending && !FlightDriver::Pause()) {
            im.unpausePending = false;
            FlightGlobals::OnGameUnpaused();  // FlightGlobals.cs:1240 (the host does not run FlightGlobals.Start, which subscribes it)
        }
    }
}

}  // namespace ksp::host
