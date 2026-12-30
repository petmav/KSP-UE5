// C ABI v2, "space center" domain (include/kspcore/kspcore_space_center.h, WP-46a): copies the view-models of
// ksp/ui/space_center_screens.hpp into the C structs, into storage that lives until the next call of the same getter. Every entry point
// catches all C++ exceptions.
#include <string>
#include <vector>

#include "../host/space_center_host.hpp"
#include "capi_internal.hpp"
#include "ksp/career/funding.hpp"
#include "ksp/science/science.hpp"
#include "ksp/save/game.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "kspcore/kspcore_space_center.h"

namespace {

using kspcore_capi::Guard;
using kspcore_capi::SetError;
using ksp::host::SpaceCenterHost;
namespace sc = ksp::ui::sc;

SpaceCenterHost* Host(kspcore_sim* sim, const char* where) {
    if (sim == nullptr || !sim->host) {
        SetError(where, sim == nullptr ? "sim is NULL" : "no game (kspcore_game_new / kspcore_game_load first)");
        return nullptr;
    }
    SpaceCenterHost& h = sim->host->SpaceCenter();
    if (!h.Active()) {
        SetError(where, "no space center scene");
        return nullptr;
    }
    return &h;
}

// runs `f(host)` for a getter of the space center; `fallback` without one
template <class R, class F>
R With(kspcore_sim* sim, const char* where, R fallback, F&& f) {
    return Guard(where, fallback, [&]() -> R {
        SpaceCenterHost* h = Host(sim, where);
        return h != nullptr ? f(*h) : fallback;
    });
}

const char* S(const char* s) { return s != nullptr ? s : ""; }

}  // namespace

extern "C" {

int kspcore_sc_set_prefab_data(kspcore_sim* sim, const char* config_text) {
    return Guard("kspcore_sc_set_prefab_data", -1, [&] {
        if (sim == nullptr || !sim->host || config_text == nullptr) {
            SetError("kspcore_sc_set_prefab_data", "no game or no text");
            return -1;
        }
        sim->host->SpaceCenter().SetPrefabData(config_text);
        return 0;
    });
}

int kspcore_space_center_terrain(kspcore_sim* sim, int enabled) {
    return Guard("kspcore_space_center_terrain", 0, [&] {
        if (sim == nullptr || !sim->host) {
            SetError("kspcore_space_center_terrain", "no game");
            return 0;
        }
        sim->host->EnableSpaceCenterTerrain(enabled != 0);
        return 1;
    });
}

const kspcore_sc_status* kspcore_sc_get_status(kspcore_sim* sim) {
    return With(sim, "kspcore_sc_get_status", static_cast<const kspcore_sc_status*>(nullptr), [](SpaceCenterHost&) -> const kspcore_sc_status* {
        static thread_local kspcore_sc_status o;
        o = {};
        o.struct_size = sizeof o;
        o.mode = ksp::HighLogic::CurrentGame() != nullptr ? static_cast<int32_t>(ksp::HighLogic::CurrentGame()->Mode) : -1;
        o.has_funds = ksp::Funding::Instance != nullptr;
        o.has_science = ksp::ResearchAndDevelopment::Instance != nullptr;
        if (ksp::Funding::Instance != nullptr) o.funds = ksp::Funding::Instance->Funds();
        if (ksp::ResearchAndDevelopment::Instance != nullptr) o.science = ksp::ResearchAndDevelopment::Instance->Science();
        if (ksp::Reputation::Instance != nullptr) o.reputation = ksp::Reputation::CurrentRep();
        return &o;
    });
}

int kspcore_sc_last_result(kspcore_sim* sim, int32_t* ok, const char** message) {
    return Guard("kspcore_sc_last_result", 0, [&] {
        if (sim == nullptr || !sim->host) return 0;
        const SpaceCenterHost& h = sim->host->SpaceCenter();
        if (ok != nullptr) *ok = h.LastResult().ok ? 1 : 0;
        if (message != nullptr) *message = h.LastResult().message.c_str();
        return h.LastCommand();
    });
}

uint32_t kspcore_sc_rd_nodes(kspcore_sim* sim, const char* search, const kspcore_rd_node** out) {
    if (out != nullptr) *out = nullptr;
    return With(sim, "kspcore_sc_rd_nodes", 0u, [&](SpaceCenterHost&) -> uint32_t {
        static thread_local std::vector<sc::RDNodeView> data;
        static thread_local std::vector<kspcore_rd_node> nodes;
        static thread_local std::vector<std::vector<kspcore_rd_parent>> parents;
        data = sc::RDNodes(S(search));
        nodes.assign(data.size(), {});
        parents.assign(data.size(), {});
        for (size_t i = 0; i < data.size(); ++i) {
            const sc::RDNodeView& v = data[i];
            for (size_t p = 0; p < v.parents.size(); ++p)
                parents[i].push_back({sizeof(kspcore_rd_parent), v.parents[p], v.lineFrom[p].c_str(), v.lineTo[p].c_str()});
            kspcore_rd_node& o = nodes[i];
            o.struct_size = sizeof o;
            o.state = static_cast<int32_t>(v.state);
            o.id = v.id.c_str();
            o.node_name = v.nodeName.c_str();
            o.title = v.title.c_str();
            o.description = v.description.c_str();
            o.icon = v.icon.c_str();
            o.x = v.x;
            o.y = v.y;
            o.z = v.z;
            o.scale = v.scale;
            o.science_cost = v.scienceCost;
            o.any_parent_to_unlock = v.anyParentToUnlock;
            o.parts_total = v.partsTotal;
            o.parts_not_unlocked = v.partsNotUnlocked;
            o.search_hit = v.searchHit;
            o.parent_count = static_cast<uint32_t>(parents[i].size());
            o.parents = parents[i].empty() ? nullptr : parents[i].data();
        }
        if (out != nullptr) *out = nodes.empty() ? nullptr : nodes.data();
        return static_cast<uint32_t>(nodes.size());
    });
}

const kspcore_rd_panel* kspcore_sc_rd_panel(kspcore_sim* sim, const char* tech_id, const char* search) {
    return With(sim, "kspcore_sc_rd_panel", static_cast<const kspcore_rd_panel*>(nullptr), [&](SpaceCenterHost&) -> const kspcore_rd_panel* {
        static thread_local sc::RDPanelView v;
        static thread_local std::vector<kspcore_rd_part> parts;
        static thread_local kspcore_rd_panel o;
        v = sc::RDPanel(S(tech_id), S(search));
        parts.clear();
        for (const sc::RDPartView& p : v.parts)
            parts.push_back({sizeof(kspcore_rd_part), p.purchased, p.name.c_str(), p.title.c_str(), p.label.c_str(), p.entryCost, p.searchHit});
        o = {};
        o.struct_size = sizeof o;
        o.node_shown = v.nodeShown;
        o.id = v.id.c_str();
        o.title = v.title.c_str();
        o.description = v.description.c_str();
        o.requires_caption = v.requiresCaption.c_str();
        o.button = static_cast<int32_t>(v.button);
        o.button_enabled = v.buttonEnabled;
        o.button_text = v.buttonText.c_str();
        o.part_count = static_cast<uint32_t>(parts.size());
        o.parts = parts.empty() ? nullptr : parts.data();
        o.science_cost_limit = sc::RDScienceCostLimit();
        return &o;
    });
}

const kspcore_rd_archive* kspcore_sc_rd_archive(kspcore_sim* sim, const char* body, const char* experiment, const char* situation,
                                                const char* biome, int sort_column, int ascending) {
    return With(sim, "kspcore_sc_rd_archive", static_cast<const kspcore_rd_archive*>(nullptr), [&](SpaceCenterHost&) -> const kspcore_rd_archive* {
        static thread_local sc::RDArchiveView v;
        static thread_local std::vector<kspcore_rd_report> reports;
        static thread_local kspcore_rd_archive o;
        v = sc::RDArchive({S(body), S(experiment), S(situation), S(biome), sort_column, ascending != 0});
        reports.clear();
        for (const sc::RDReport& r : v.reports)
            reports.push_back({sizeof(kspcore_rd_report), r.data, r.value, r.science, r.id.c_str(), r.title.c_str(), r.body.c_str(),
                               r.situation.c_str(), r.biome.c_str()});
        o = {};
        o.struct_size = sizeof o;
        o.total = static_cast<uint32_t>(v.total);
        o.count = static_cast<uint32_t>(reports.size());
        o.reports = reports.empty() ? nullptr : reports.data();
        o.found_text = v.foundText.c_str();
        return &o;
    });
}

const kspcore_crew_view* kspcore_sc_astronauts(kspcore_sim* sim) {
    return With(sim, "kspcore_sc_astronauts", static_cast<const kspcore_crew_view*>(nullptr), [](SpaceCenterHost&) -> const kspcore_crew_view* {
        static thread_local sc::AstronautComplexView v;
        static thread_local std::vector<kspcore_crew_row> rows;
        static thread_local kspcore_crew_view o;
        v = sc::AstronautComplex();
        rows.clear();
        for (const sc::CrewRow& r : v.rows)
            rows.push_back({sizeof(kspcore_crew_row), static_cast<int32_t>(r.list), r.name.c_str(), r.trait.c_str(), r.label.c_str(), r.type,
                            r.level, r.courage, r.stupidity, r.veteran, r.female, static_cast<int32_t>(r.button), r.buttonEnabled});
        o = {};
        o.struct_size = sizeof o;
        o.count = static_cast<uint32_t>(rows.size());
        o.rows = rows.empty() ? nullptr : rows.data();
        o.active_crew = v.activeCrew;
        o.crew_limit = v.crewLimit;
        o.hire_cost = v.hireCost;
        o.hire_cost_shown = v.hireCostShown;
        o.active_text = v.activeText.c_str();
        o.available_tab = v.availableTab.c_str();
        o.assigned_tab = v.assignedTab.c_str();
        o.lost_tab = v.lostTab.c_str();
        o.hire_cost_text = v.hireCostText.c_str();
        return &o;
    });
}

const kspcore_contract_view* kspcore_sc_contracts(kspcore_sim* sim, int display, int archive) {
    return With(sim, "kspcore_sc_contracts", static_cast<const kspcore_contract_view*>(nullptr), [&](SpaceCenterHost&) -> const kspcore_contract_view* {
        static thread_local sc::MissionControlView v;
        static thread_local std::vector<kspcore_contract_row> rows;
        static thread_local kspcore_contract_view o;
        v = sc::MissionControl(static_cast<sc::MissionDisplay>(display), static_cast<sc::MissionArchive>(archive));
        rows.clear();
        for (const sc::ContractRow& r : v.contracts)
            rows.push_back({sizeof(kspcore_contract_row), r.state, r.guid.c_str(), r.title.c_str(), r.label.c_str(), r.info.c_str(),
                            r.agent.c_str(), r.agentLogo.c_str(), r.dateCaption.c_str(), r.dateText.c_str(), r.prestige, r.canAccept,
                            r.canDecline, r.canCancel, r.fundsAdvance, r.fundsCompletion, r.fundsFailure, r.scienceCompletion,
                            r.reputationCompletion, r.reputationFailure});
        o = {};
        o.struct_size = sizeof o;
        o.count = static_cast<uint32_t>(rows.size());
        o.rows = rows.empty() ? nullptr : rows.data();
        o.active_count = v.activeCount;
        o.limit = v.limit;
        o.accept_enabled = v.acceptEnabled;
        o.stats_text = v.statsText.c_str();
        return &o;
    });
}

const char* kspcore_sc_contract_details(kspcore_sim* sim, const char* guid) {
    return With(sim, "kspcore_sc_contract_details", "", [&](SpaceCenterHost&) -> const char* {
        static thread_local std::string s;
        s = sc::MissionDetails(S(guid));
        return s.c_str();
    });
}

const char* kspcore_sc_contract_agent(kspcore_sim* sim, const char* guid) {
    return With(sim, "kspcore_sc_contract_agent", "", [&](SpaceCenterHost&) -> const char* {
        static thread_local std::string s;
        s = sc::MissionAgentDetails(S(guid));
        return s.c_str();
    });
}

}  // extern "C"

namespace {

kspcore_strategy_row StrategyC(const sc::StrategyRow& r) {
    return {sizeof(kspcore_strategy_row), r.active, r.name.c_str(), r.title.c_str(), r.department.c_str(), r.description.c_str(),
            r.effect.c_str(), r.icon.c_str(), r.reason.c_str(), r.canActivate, r.canDeactivate, r.hasSlider, r.factor, r.initialCostFunds,
            r.initialCostScience, r.initialCostReputation};
}

}  // namespace

extern "C" {

const kspcore_administration_view* kspcore_sc_administration(kspcore_sim* sim) {
    return With(sim, "kspcore_sc_administration", static_cast<const kspcore_administration_view*>(nullptr),
                [](SpaceCenterHost&) -> const kspcore_administration_view* {
                    static thread_local sc::AdministrationView v;
                    static thread_local std::vector<kspcore_department_row> departments;
                    static thread_local std::vector<kspcore_strategy_row> strategies;
                    static thread_local kspcore_administration_view o;
                    v = sc::Administration();
                    departments.clear();
                    strategies.clear();
                    for (const sc::DepartmentRow& d : v.departments)
                        departments.push_back({sizeof(kspcore_department_row), d.name.c_str(), d.title.c_str(), d.description.c_str(),
                                               d.headName.c_str(), d.avatar.c_str(), d.color.c_str()});
                    for (const sc::StrategyRow& s : v.strategies) strategies.push_back(StrategyC(s));
                    o = {};
                    o.struct_size = sizeof o;
                    o.department_count = static_cast<uint32_t>(departments.size());
                    o.departments = departments.empty() ? nullptr : departments.data();
                    o.strategy_count = static_cast<uint32_t>(strategies.size());
                    o.strategies = strategies.empty() ? nullptr : strategies.data();
                    o.active_count = v.activeCount;
                    o.max_active = v.maxActive;
                    o.max_commit = v.maxCommit;
                    o.active_text = v.activeText.c_str();
                    return &o;
                });
}

const kspcore_strategy_row* kspcore_sc_strategy(kspcore_sim* sim, const char* name, float factor) {
    return With(sim, "kspcore_sc_strategy", static_cast<const kspcore_strategy_row*>(nullptr), [&](SpaceCenterHost&) -> const kspcore_strategy_row* {
        static thread_local sc::StrategyRow v;
        static thread_local kspcore_strategy_row o;
        if (!sc::AdministrationSelect(S(name), factor, v).ok) return nullptr;
        o = StrategyC(v);
        return &o;
    });
}

const kspcore_facility_view* kspcore_sc_facility(kspcore_sim* sim, const char* facility_name) {
    return With(sim, "kspcore_sc_facility", static_cast<const kspcore_facility_view*>(nullptr), [&](SpaceCenterHost& h) -> const kspcore_facility_view* {
        static thread_local sc::FacilityView v;
        static thread_local kspcore_facility_view o;
        ksp::SpaceCenterBuilding* b = h.Building(S(facility_name));
        if (b == nullptr) return nullptr;
        v = sc::FacilityMenu(S(facility_name), b);
        o = {sizeof o,       v.hasFacility,  v.id.c_str(),        v.name.c_str(),       v.level,
             v.maxLevel,     v.operational,  v.damage,            v.upgradeCost,        v.repairCost,
             v.upgradeEnabled, v.repairEnabled, v.enterEnabled,   v.levelText.c_str(),  v.nextLevelText.c_str(),
             v.levelField.c_str(), v.statusText.c_str(), v.upgradeText.c_str(), v.repairText.c_str()};
        return &o;
    });
}

}  // extern "C"
