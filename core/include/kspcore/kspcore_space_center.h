/*
 * kspcore C ABI v2, domain header "space center" (WP-46a): the view-models of the building screens of the space center (R&D and its
 * science archive, Astronaut Complex, Mission Control, Administration, the facility context menu). Core owns the models
 * (ksp/ui/space_center_screens.hpp); the shell only draws what these structs hold.
 *
 * The screens need a game and a running SPACECENTER scene (kspcore_scene_loaded); the facilities, the career modules and the commands
 * live exactly as long as that scene. Without it every getter answers NULL / 0 (kspcore_last_error).
 *
 * Lifetime: every pointer below is core-owned and valid until the next call of the same getter, kspcore_scene_loaded or
 * kspcore_sim_destroy. Strings are UTF-8, NUL terminated and never NULL; rich-text tags are KSP's (TextMeshPro).
 *
 * Commands go through kspcore_commands_submit (kspcore_frame.h) with kinds from 100; they apply at the start of the next
 * kspcore_frame and kspcore_sc_last_result tells what became of the last one.
 *
 * Positions of R&D nodes are the tree's own (TechTree.cfg "pos"). Pictures are named, not shipped: a node's `icon` and a strategy's
 * `icon` are GameDatabase / sprite names, an agent's `agent_logo` a GameDatabase URL; kerbal portraits and building pictures are the
 * shell's (Unity prefabs).
 */
#ifndef KSPCORE_SPACE_CENTER_H
#define KSPCORE_SPACE_CENTER_H

#include <stddef.h>
#include <stdint.h>

#include "kspcore_c.h"

#define KSPCORE_SPACE_CENTER_ABI 1

#ifdef __cplusplus
extern "C" {
#endif

#define KSPCORE_CMD_RD_RESEARCH 100        /* text: tech id (RDController.ActionButtonClick on an unresearched node) */
#define KSPCORE_CMD_RD_PURCHASE_ALL 101    /* text: tech id (the same button on a researched node) */
#define KSPCORE_CMD_RD_PURCHASE_PART 102   /* text: part name (PartListTooltipController) */
#define KSPCORE_CMD_CREW_HIRE 103          /* text: kerbal name (an applicant) */
#define KSPCORE_CMD_CREW_DISMISS 104       /* text: kerbal name (sack an available one, or remove a missing one) */
#define KSPCORE_CMD_CONTRACT_ACCEPT 105    /* text: contract guid */
#define KSPCORE_CMD_CONTRACT_DECLINE 106   /* text: contract guid */
#define KSPCORE_CMD_CONTRACT_CANCEL 107    /* text: contract guid */
#define KSPCORE_CMD_STRATEGY_ACTIVATE 108  /* text: strategy name, d0: commitment 0..1 (< 0: leave it) */
#define KSPCORE_CMD_STRATEGY_DEACTIVATE 109 /* text: strategy name */
#define KSPCORE_CMD_FACILITY_UPGRADE 110   /* text: facility name (SpaceCenterBuilding.facilityName) */
#define KSPCORE_CMD_FACILITY_REPAIR 111    /* text: facility name */

/* The prefab values the repo's data does not hold, as ConfigNode text, used from the next SPACECENTER load on:
 *   FACILITY { id = SpaceCenter/<name>  LEVEL { cost =  linePrefix =  textBase = } ... }   one LEVEL per upgrade level
 *   REPUTATION_CURVES { addition { key = time value [inTangent outTangent] } subtraction { ... } }   GameVariables' prefab curves
 *   SITE_GENERATOR { GreekMap { Element = ... } ... }   FinePrint's SiteGeneratorInfo TextAsset (waypoint and site names)
 *   CREW_NAMES { lastName = Kerman  KerbalNamesMale { Element = ... } KerbalNamesFemale KerbalSpecialNamesMale KerbalSpecialNamesFemale }
 * Without a FACILITY node that facility has no levels (it cannot be upgraded and counts as fully upgraded); without the curves
 * reputation changes evaluate to 0; without the name tables no applicants are generated, without SITE_GENERATOR site names are blank. Returns 0, or -1 with kspcore_last_error. */
int kspcore_sc_set_prefab_data(kspcore_sim* sim, const char* config_text);

/* WP-UE-64: 1 = the space center scenes hold Kerbin's ground, sea and scatter around the scene camera (PSystemSetup.SetSpaceCentre), listed as
 * in a flight: the snapshot's quads_added / quads_removed, kspcore_ocean, kspcore_scatter. 0 (the default) = none. In a running space center
 * scene it takes effect at once. The snapshot's bodies stay empty there: the quads are in Kerbin's own frame, the one that
 * kspcore_scene_camera_info's body_rotation turns into the camera's axes. The ground of the last visit is kept until a flight starts; a
 * new scene lists all of it again. Returns 1, or 0 without a sim (kspcore_last_error). */
int kspcore_space_center_terrain(kspcore_sim* sim, int enabled);

typedef struct kspcore_sc_status {
    uint32_t struct_size;
    int32_t mode;      /* Game.Modes */
    double funds;      /* Funding.Funds (0 without Funding) */
    float science;     /* ResearchAndDevelopment.Science */
    float reputation;  /* Reputation.CurrentRep */
    int32_t has_funds; /* Funding.Instance != null */
    int32_t has_science;
} kspcore_sc_status;
const kspcore_sc_status* kspcore_sc_get_status(kspcore_sim* sim);

/* the result of the last command of this domain: returns its kind (0: none yet). `ok` 0: refused, `message` the screen message KSP
 * shows for it ("" when KSP shows none). */
int kspcore_sc_last_result(kspcore_sim* sim, int32_t* ok, const char** message);

/* ---- R&D (RDController.cs, RDNode.cs, RDTech.cs, RDPartList.cs, RDTechTreeSearchBar.cs) -------------------------------------- */

#define KSPCORE_RD_RESEARCHED 0
#define KSPCORE_RD_RESEARCHABLE 1
#define KSPCORE_RD_FADED 2
#define KSPCORE_RD_HIDDEN 3

typedef struct kspcore_rd_parent {
    uint32_t struct_size;
    int32_t index; /* into the node array */
    const char* line_from; /* RDNode.Anchor names */
    const char* line_to;
} kspcore_rd_parent;

typedef struct kspcore_rd_node {
    uint32_t struct_size;
    int32_t state; /* KSPCORE_RD_* */
    const char* id;
    const char* node_name;
    const char* title; /* localisation already applied */
    const char* description;
    const char* icon;
    float x, y, z, scale;
    int32_t science_cost;
    int32_t any_parent_to_unlock;
    int32_t parts_total;
    int32_t parts_not_unlocked;
    int32_t search_hit;
    uint32_t parent_count;
    const kspcore_rd_parent* parents;
} kspcore_rd_node;
/* returns the node count; `search` may be NULL */
uint32_t kspcore_sc_rd_nodes(kspcore_sim* sim, const char* search, const kspcore_rd_node** out);

#define KSPCORE_RD_BUTTON_NONE 0
#define KSPCORE_RD_BUTTON_RESEARCH 1
#define KSPCORE_RD_BUTTON_PURCHASE 2

typedef struct kspcore_rd_part {
    uint32_t struct_size;
    int32_t purchased;
    const char* name;
    const char* title;
    const char* label;
    int32_t entry_cost;
    int32_t search_hit;
} kspcore_rd_part;

typedef struct kspcore_rd_panel {
    uint32_t struct_size;
    int32_t node_shown; /* 0: no such node, or it is hidden */
    const char* id;
    const char* title;
    const char* description;
    const char* requires_caption;
    int32_t button; /* KSPCORE_RD_BUTTON_* */
    int32_t button_enabled;
    const char* button_text;
    uint32_t part_count;
    const kspcore_rd_part* parts;
    float science_cost_limit; /* the R&D facility's */
} kspcore_rd_panel;
const kspcore_rd_panel* kspcore_sc_rd_panel(kspcore_sim* sim, const char* tech_id, const char* search);

typedef struct kspcore_rd_report {
    uint32_t struct_size;
    float data, value, science;
    const char* id;
    const char* title;
    const char* body;
    const char* situation;
    const char* biome;
} kspcore_rd_report;

typedef struct kspcore_rd_archive {
    uint32_t struct_size;
    uint32_t total;
    uint32_t count;
    const kspcore_rd_report* reports;
    const char* found_text;
} kspcore_rd_archive;
/* RDArchivesController: NULL / "" leaves a filter off; sort 0 title, 1 data, 2 value, 3 science */
const kspcore_rd_archive* kspcore_sc_rd_archive(kspcore_sim* sim, const char* body, const char* experiment, const char* situation,
                                                const char* biome, int sort_column, int ascending);

/* ---- Astronaut Complex (AstronautComplex.cs) ------------------------------------------------------------------------------- */

#define KSPCORE_CREW_APPLICANTS 0
#define KSPCORE_CREW_AVAILABLE 1
#define KSPCORE_CREW_ASSIGNED 2
#define KSPCORE_CREW_LOST 3
#define KSPCORE_CREW_BUTTON_NONE 0
#define KSPCORE_CREW_BUTTON_HIRE 1
#define KSPCORE_CREW_BUTTON_SACK 2
#define KSPCORE_CREW_BUTTON_REMOVE 3

typedef struct kspcore_crew_row {
    uint32_t struct_size;
    int32_t list;   /* KSPCORE_CREW_* */
    const char* name;
    const char* trait; /* experience trait title */
    const char* label;
    int32_t type;   /* ProtoCrewMember.KerbalType */
    int32_t level;
    float courage, stupidity;
    int32_t veteran, female;
    int32_t button; /* KSPCORE_CREW_BUTTON_* */
    int32_t button_enabled;
} kspcore_crew_row;

typedef struct kspcore_crew_view {
    uint32_t struct_size;
    uint32_t count;
    const kspcore_crew_row* rows;
    int32_t active_crew;
    int32_t crew_limit; /* INT32_MAX: unlimited */
    double hire_cost;
    int32_t hire_cost_shown;
    const char* active_text;
    const char* available_tab;
    const char* assigned_tab;
    const char* lost_tab;
    const char* hire_cost_text;
} kspcore_crew_view;
const kspcore_crew_view* kspcore_sc_astronauts(kspcore_sim* sim);

/* ---- Mission Control (MissionControl.cs) ------------------------------------------------------------------------------------ */

#define KSPCORE_MC_AVAILABLE 0
#define KSPCORE_MC_ACTIVE 1
#define KSPCORE_MC_ARCHIVE 2
#define KSPCORE_MC_ARCHIVE_ALL 0
#define KSPCORE_MC_ARCHIVE_COMPLETED 1
#define KSPCORE_MC_ARCHIVE_FAILED 2
#define KSPCORE_MC_ARCHIVE_CANCELLED 3

typedef struct kspcore_contract_row {
    uint32_t struct_size;
    int32_t state;    /* Contract.State */
    const char* guid;
    const char* title;
    const char* label;
    const char* info;
    const char* agent;
    const char* agent_logo;
    const char* date_caption;
    const char* date_text;
    int32_t prestige; /* Contract.ContractPrestige */
    int32_t can_accept, can_decline, can_cancel;
    double funds_advance, funds_completion, funds_failure;
    float science_completion, reputation_completion, reputation_failure;
} kspcore_contract_row;

typedef struct kspcore_contract_view {
    uint32_t struct_size;
    uint32_t count;
    const kspcore_contract_row* rows;
    int32_t active_count;
    int32_t limit; /* INT32_MAX: unlimited */
    int32_t accept_enabled;
    const char* stats_text;
} kspcore_contract_view;
/* display KSPCORE_MC_*; `archive` filters KSPCORE_MC_ARCHIVE. Listing marks the listed contracts Seen (as the screen does). */
const kspcore_contract_view* kspcore_sc_contracts(kspcore_sim* sim, int display, int archive);
/* MissionControlTextRich of one contract (marks it Read); "" for an unknown guid */
const char* kspcore_sc_contract_details(kspcore_sim* sim, const char* guid);
const char* kspcore_sc_contract_agent(kspcore_sim* sim, const char* guid);

/* ---- Administration (Administration.cs) ------------------------------------------------------------------------------------- */

typedef struct kspcore_department_row {
    uint32_t struct_size;
    const char* name;
    const char* title;
    const char* description;
    const char* head_name;
    const char* avatar;
    const char* color;
} kspcore_department_row;

typedef struct kspcore_strategy_row {
    uint32_t struct_size;
    int32_t active;
    const char* name;
    const char* title;
    const char* department;
    const char* description;
    const char* effect;
    const char* icon;
    const char* reason; /* why it cannot be activated / deactivated */
    int32_t can_activate, can_deactivate, has_slider;
    float factor;
    float initial_cost_funds, initial_cost_science, initial_cost_reputation;
} kspcore_strategy_row;

typedef struct kspcore_administration_view {
    uint32_t struct_size;
    uint32_t department_count;
    const kspcore_department_row* departments;
    uint32_t strategy_count;
    const kspcore_strategy_row* strategies;
    int32_t active_count, max_active;
    float max_commit;
    const char* active_text;
} kspcore_administration_view;
const kspcore_administration_view* kspcore_sc_administration(kspcore_sim* sim);
/* one strategy with the commitment slider at `factor` (0..1; < 0 leaves it); NULL for an unknown name */
const kspcore_strategy_row* kspcore_sc_strategy(kspcore_sim* sim, const char* name, float factor);

/* ---- facility context menu (KSCFacilityContextMenu.cs) ---------------------------------------------------------------------- */

typedef struct kspcore_facility_view {
    uint32_t struct_size;
    int32_t has_facility; /* 0: no upgrade levels known */
    const char* id;
    const char* name;
    int32_t level, max_level;
    int32_t operational;
    float damage;
    float upgrade_cost, repair_cost;
    int32_t upgrade_enabled, repair_enabled, enter_enabled;
    const char* level_text;
    const char* next_level_text;
    const char* level_field;
    const char* status_text;
    const char* upgrade_text;
    const char* repair_text;
} kspcore_facility_view;
const kspcore_facility_view* kspcore_sc_facility(kspcore_sim* sim, const char* facility_name);

#ifdef __cplusplus
}
#endif

#endif /* KSPCORE_SPACE_CENTER_H */
