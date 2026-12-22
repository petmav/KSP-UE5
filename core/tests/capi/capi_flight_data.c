/*
 * WP-UE-04d: flight screen data through the C ABI.
 *   1. The staging stack's delta-v and stage masses follow a burn (VesselDeltaV.cs:943-1008: every DELTAV_ACTIVE_STAGE_UPDATE_SECS, 0.2 s).
 *      Jumping Flea on the pad, its solid booster lit. Independent reference: part masses, resource densities, vacuum Isp and maximum
 *      thrust read from the mirror's cfg files, the propellant left read from kspcore_part_resources, and dv = Isp g0 ln(m0 / m1).
 *      Tolerance, fixed before the first run:
 *        - masses: the port's float32 sums of about ten parts, 1e-5 t; delta-v: 1e-5 relative (float mass, float Isp);
 *        - time: at a frame where the value changed, the calculation ran at most one physics step of burn before the amounts read;
 *          between updates, at most 0.2 s plus two steps (the timer is "more than" 0.2 s, checked once per step).
 *
 *   capi_flight_data <game_root> <data_dir> <reduced_model_dir> <saves_dir> <jumping_flea_craft> <kerbal_1_5_craft>
 */
#include "capi_followups_common.h"

#define G0 9.80665
#define STEP 0.02
#define UPDATE_SECS 0.2

static const char* game_root;

/* ---- the reference, from the cfg files ---------------------------------------------------------------------------------------- */

static kspcore_confignode* load_cfg(const char* rel) {
    char path[1024];
    kspcore_confignode* n;
    snprintf(path, sizeof path, "%s/GameData/Squad/%s", game_root, rel);
    n = kspcore_confignode_load(path);
    CHECK(n != NULL);
    return n;
}

static double part_number(const char* rel, const char* name) {
    kspcore_confignode* root = load_cfg(rel);
    const double v = number(child(root, "PART", 0), name);
    kspcore_confignode_release(root);
    return v;
}

static double density(const char* resource) {
    kspcore_confignode* root = load_cfg("Resources/ResourcesGeneric.cfg");
    double d = -1.0;
    int i;
    for (i = 0; d < 0.0; ++i) {
        const kspcore_confignode* n = child(root, "RESOURCE_DEFINITION", i);
        if (strcmp(text_of(n, "name"), resource) == 0) d = number(n, "density");
    }
    kspcore_confignode_release(root);
    return d;
}

/* the SRB's vacuum Isp (atmosphereCurve key at pressure 0) */
static double vacuum_isp_of(const char* rel);

/* the SRB's vacuum Isp */
static double vacuum_isp(const char* rel) { return vacuum_isp_of(rel); }

static double vacuum_isp_of(const char* rel) {
    kspcore_confignode* root = load_cfg(rel);
    const kspcore_confignode* part = child(root, "PART", 0);
    double isp = 0.0;
    int i;
    for (i = 0;; ++i) {
        const kspcore_confignode* m = child(part, "MODULE", i);
        if (strcmp(text_of(m, "name"), "ModuleEngines") != 0 && strcmp(text_of(m, "name"), "ModuleEnginesFX") != 0) continue;
        CHECK(sscanf(text_of(child(m, "atmosphereCurve", 0), "key"), "%*s %lf", &isp) == 1);
        break;
    }
    kspcore_confignode_release(root);
    return isp;
}

/* ---- the live values ---------------------------------------------------------------------------------------------------------- */

static uint32_t part_named(const char* model) {
    const kspcore_snapshot_view* s = snap();
    uint32_t i;
    for (i = 0; i < s->part_count; ++i) {
        const char* name = kspcore_game_model_name(s->parts[i].model_id);
        if (s->parts[i].vessel_id == s->frame.active_vessel_id && name != NULL && strcmp(name, model) == 0) return s->parts[i].id;
    }
    return 0;
}

static double amount_of(uint32_t part, const char* resource) {
    kspcore_part_resource rows[16];
    const size_t n = kspcore_part_resources(sim, part, rows, 16);
    size_t i;
    for (i = 0; i < n && i < 16; ++i)
        if (strcmp(rows[i].name, resource) == 0) return rows[i].amount;
    CHECK(0 && "no such resource on the part");
    return 0.0;
}

static const kspcore_staging_stage* stage_of(int32_t inverse_stage) {
    const kspcore_staging_view* v = kspcore_view_staging(sim);
    uint32_t i;
    CHECK(v != NULL && v->valid);
    for (i = 0; i < v->stage_count; ++i)
        if (v->stages[i].inverse_stage == inverse_stage) return &v->stages[i];
    CHECK(0 && "no such stage");
    return NULL;
}

/* ---- 1. delta-v follows the burn ---------------------------------------------------------------------------------------------- */

#define SRB_CFG "Parts/Engine/Size1_SRBs/solidBoosterRT-5_v2.cfg"

static void burn_follows(void) {
    uint32_t srb, pod;
    double dry, mono, solid_density, isp, mdot, fuel0, last_start = 0.0;
    double worst_change = 0.0, worst_hold = 0.0;
    int frame, updates = 0, checked = 0;

    srb = part_named("solidBooster.sm.v2");
    pod = part_named("mk1pod.v2");
    CHECK(srb != 0 && pod != 0);
    /* dry mass = the sum of Part.mass (DeltaVPartInfo.cs:204), which in flight is the cfg mass for a crewed pod: PartLoader.cs:1226 takes
     * kerbalCrewMass per seat off the prefab and Part.cs:4175 adds it per kerbal aboard. A kerbal's jetpack, chute and EVA propellant are
     * in other fields (kerbalResourceMass, inventoryMass), which the delta-v calculation does not read. */
    dry = part_number("Parts/Command/mk1pod_v2/mk1Pod_v2.cfg", "mass") + part_number("Parts/Utility/parachuteMk1/parachuteMk1.cfg", "mass") +
          2.0 * part_number("Parts/Science/GooExperiment/gooExperiment.cfg", "mass") + part_number(SRB_CFG, "mass") +
          3.0 * part_number("Parts/Aero/basicFin/basicFin.cfg", "mass");
    mono = amount_of(pod, "MonoPropellant") * density("MonoPropellant");
    solid_density = density("SolidFuel");
    isp = vacuum_isp(SRB_CFG);
    {
        kspcore_confignode* root = load_cfg(SRB_CFG);
        const kspcore_confignode* part = child(root, "PART", 0);
        double thrust = 0.0;
        int i;
        for (i = 0; thrust == 0.0; ++i) {
            const kspcore_confignode* m = child(part, "MODULE", i);
            if (strcmp(text_of(m, "name"), "ModuleEngines") == 0) thrust = number(m, "maxThrust");
        }
        mdot = thrust / (isp * G0); /* t/s */
        kspcore_confignode_release(root);
    }
    fuel0 = amount_of(srb, "SolidFuel");
    printf("dry %.4f t, monopropellant %.4f t, solid fuel %.1f units at %.4f t, Isp %.0f s, %.5f t/s\n", dry, mono, fuel0, solid_density, isp,
           mdot);

    CHECK(kspcore_view_staging(sim)->delta_v_ready == 1);
    printf("on the pad: stage mass %.5f to %.5f t (ref %.5f), dv %.2f m/s\n", stage_of(1)->start_mass, stage_of(1)->end_mass,
           dry + mono + fuel0 * solid_density, stage_of(1)->dv_vac);
    CHECK(fabs(stage_of(1)->start_mass - (dry + mono + fuel0 * solid_density)) < 1e-5);
    tap(KEY_SPACE);
    for (frame = 0; frame < 300; ++frame) {
        const kspcore_staging_stage* st;
        double fuel, m1, m0, lag, dv_hi, dv_lo;
        int changed;
        frames(1);
        fuel = amount_of(srb, "SolidFuel");
        if (fuel < 0.02 * fuel0) break;
        st = stage_of(1);
        CHECK(st->has_delta_v == 1);
        m1 = dry + mono;
        m0 = m1 + fuel * solid_density;
        changed = fabs(st->start_mass - last_start) > 1e-7;
        last_start = st->start_mass;
        if (frame < 15 || fuel > fuel0 - 1e-6) continue; /* ignition and the first update */
        lag = changed ? mdot * STEP : mdot * (UPDATE_SECS + 2.0 * STEP);
        dv_lo = isp * G0 * log(m0 / m1);
        dv_hi = isp * G0 * log((m0 + lag) / m1);
        if (frame % 25 == 0)
            printf("  frame %3d: fuel %7.2f, stage mass %.5f (ref %.5f) t, dv %8.2f (ref %8.2f) m/s\n", frame, fuel, st->start_mass, m0,
                   st->dv_vac, dv_lo);
        if (!(st->start_mass >= m0 - 1e-5 && st->start_mass <= m0 + lag + 1e-5))
            printf("  frame %d: fuel %.2f, stage mass %.5f t (ref %.5f), dv %.2f m/s (ref %.2f)\n", frame, fuel, st->start_mass, m0,
                   st->dv_vac, dv_lo);
        CHECK(st->start_mass >= m0 - 1e-5 && st->start_mass <= m0 + lag + 1e-5);
        CHECK(fabs(st->end_mass - m1) < 1e-5);
        CHECK(st->dv_vac >= dv_lo * (1.0 - 1e-5) && st->dv_vac <= dv_hi * (1.0 + 1e-5));
        CHECK(fabs(kspcore_view_staging(sim)->total_dv_vac - st->dv_vac) <= dv_hi * 1e-5);
        if (changed) {
            ++updates;
            if (st->start_mass - m0 > worst_change) worst_change = st->start_mass - m0;
        } else if (st->start_mass - m0 > worst_hold) {
            worst_hold = st->start_mass - m0;
        }
        ++checked;
    }
    printf("burn: %d frames checked, %d updates, largest lag %.5f t at an update and %.5f t between updates; %.1f of %.1f units left\n",
           checked, updates, worst_change, worst_hold, amount_of(srb, "SolidFuel"), fuel0);
    CHECK(checked > 100 && updates > checked / 15);
}

/* ---- 3. the part window: title, vessel type, counts, labels, and changing a field -------------------------------------------- */

/* the field item `name` of the part's window; returns its module index, -1 when the window does not list it */
static int field_module(uint32_t part, const char* name, char* value_text, size_t size) {
    static kspcore_part_window_item items[64];
    const size_t n = kspcore_part_window(sim, part, items, 64);
    size_t i;
    for (i = 0; i < n && i < 64; ++i)
        if (items[i].kind == KSPCORE_PART_ITEM_FIELD && strcmp(items[i].name, name) == 0) {
            if (value_text != NULL) snprintf(value_text, size, "%s", items[i].value_text);
            return items[i].module_index;
        }
    return -1;
}

static kspcore_part_field_control control_of(uint32_t part, int module, const char* name) {
    kspcore_part_field_control c;
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    CHECK(kspcore_part_field(sim, part, module, name, &c) == 1);
    return c;
}

static void set_field(uint32_t part, int module, const char* name, double value) {
    command(KSPCORE_CMD_PART_FIELD, (int)part, module, value, 0.0, name);
}

static void window_data(uint32_t srb) {
    kspcore_confignode* root = load_cfg(SRB_CFG);
    const char* title = kspcore_game_localize(text_of(child(root, "PART", 0), "title"), NULL);
    uint32_t i, ships = 0, debris = 0;
    CHECK(title[0] != '#' && title[0] != '\0');
    printf("part title: %s\n", kspcore_part_title(sim, srb));
    CHECK(strncmp(kspcore_part_title(sim, srb), title, strlen(kspcore_part_title(sim, srb))) == 0 && kspcore_part_title(sim, srb)[0] != '\0');
    CHECK(kspcore_part_title(sim, 0)[0] == '\0');
    kspcore_confignode_release(root);

    /* VesselType of the launched craft (the craft file's type = Ship) and the filter buttons' numbers against the snapshot */
    CHECK(active()->vessel_type == KSPCORE_VESSELTYPE_SHIP);
    for (i = 0; i < snap()->vessel_count; ++i) {
        ships += snap()->vessels[i].vessel_type == KSPCORE_VESSELTYPE_SHIP;
        debris += snap()->vessels[i].vessel_type == KSPCORE_VESSELTYPE_DEBRIS;
    }
    printf("filter counts: ships %d, debris %d, flags %d\n", kspcore_view_map_filter_count(sim, KSPCORE_FILTER_SHIPS),
           kspcore_view_map_filter_count(sim, KSPCORE_FILTER_DEBRIS), kspcore_view_map_filter_count(sim, KSPCORE_FILTER_FLAGS));
    CHECK(kspcore_view_map_filter_count(sim, KSPCORE_FILTER_SHIPS) == (int32_t)ships && ships >= 1);
    CHECK(kspcore_view_map_filter_count(sim, KSPCORE_FILTER_DEBRIS) == (int32_t)debris);

    /* UIPartActionResource.cs:26: "Monopropellant" is 14 characters and keeps its name, "Electric Charge" is 15 and is excepted */
    CHECK(strcmp(kspcore_part_resource_label("MonoPropellant"), "") == 0);
    CHECK(strcmp(kspcore_part_resource_label("ElectricCharge"), "") == 0);
    CHECK(strcmp(kspcore_part_resource_label("no such resource"), "") == 0);
}

/* Kerbal 1-5: two boosters and the LV-T45 fire together (stage 6) and the boosters leave first, so the liquid engine's thrust limiter
 * changes the stage's delta-v. Reference (vacuum, constant flows): the stage ends when the boosters are empty; dv = Isp g0
 * ln(m0 / (m0 - burnt)) with Isp = total thrust over total flow, thrusts and Isp from the cfg files. m0 is the stage's own start mass
 * (the calculation's mass is checked against the cfg files in part 1; it does not depend on the limiter). Tolerance 1e-4 relative.
 * The drain of the liquid propellant after ignition at full throttle: flow = limiter x maxThrust / (Isp_vac g0) at any pressure,
 * tolerance one physics step. */
#define SRB2_CFG "Parts/Engine/Size1_SRBs/solidBoosterRT-10_v2.cfg"
#define LIQUID_CFG "Parts/Engine/liquidEngineLV-T45/liquidEngineLV-T45.cfg"
#define KEY_Z 122

static double max_thrust(const char* rel) {
    kspcore_confignode* root = load_cfg(rel);
    const kspcore_confignode* part = child(root, "PART", 0);
    double thrust = 0.0;
    int i;
    for (i = 0; thrust == 0.0; ++i) {
        const kspcore_confignode* m = child(part, "MODULE", i);
        if (strcmp(text_of(m, "name"), "ModuleEngines") == 0 || strcmp(text_of(m, "name"), "ModuleEnginesFX") == 0)
            thrust = number(m, "maxThrust");
    }
    kspcore_confignode_release(root);
    return thrust;
}

/* the parts of the active vessel of one model */
static uint32_t parts_named(const char* model, uint32_t* out, uint32_t capacity) {
    const kspcore_snapshot_view* s = snap();
    uint32_t i, n = 0;
    for (i = 0; i < s->part_count && n < capacity; ++i)
        if (s->parts[i].vessel_id == s->frame.active_vessel_id && strcmp(kspcore_game_model_name(s->parts[i].model_id), model) == 0)
            out[n++] = s->parts[i].id;
    return n;
}

static double liquid_mass(void) {
    const kspcore_snapshot_view* s = snap();
    const double lf = density("LiquidFuel"), ox = density("Oxidizer");
    double m = 0.0;
    uint32_t i;
    for (i = 0; i < s->part_count; ++i) {
        kspcore_part_resource rows[16];
        const size_t n = kspcore_part_resources(sim, s->parts[i].id, rows, 16);
        size_t k;
        for (k = 0; k < n && k < 16; ++k) {
            if (strcmp(rows[k].name, "LiquidFuel") == 0) m += rows[k].amount * lf;
            if (strcmp(rows[k].name, "Oxidizer") == 0) m += rows[k].amount * ox;
        }
    }
    return m;
}

/* the limiter the craft file saves for its first part of a model (%), as a fraction */
static double craft_limiter(const char* craft, const char* model) {
    kspcore_confignode* root = kspcore_confignode_load(craft);
    double value = -1.0;
    int i, k;
    CHECK(root != NULL);
    for (i = 0; value < 0.0; ++i) {
        const kspcore_confignode* part = child(root, "PART", i);
        const char* name = text_of(part, "part");
        if (strncmp(name, model, strlen(model)) != 0 || name[strlen(model)] != '_') continue;
        for (k = 0; value < 0.0; ++k) {
            const kspcore_confignode* m = child(part, "MODULE", k);
            if (strcmp(text_of(m, "name"), "ModuleEngines") == 0 || strcmp(text_of(m, "name"), "ModuleEnginesFX") == 0)
                value = number(m, "thrustPercentage") / 100.0;
        }
    }
    kspcore_confignode_release(root);
    return value;
}

static double srb_limiter;

static double stage6_dv(double limiter, double m0) {
    const double fs = 2.0 * srb_limiter * max_thrust(SRB2_CFG), fl = limiter * max_thrust(LIQUID_CFG);
    const double is = vacuum_isp_of(SRB2_CFG), il = vacuum_isp_of(LIQUID_CFG);
    const double ms = fs / (is * G0), ml = fl / (il * G0);
    double solid;
    kspcore_confignode* root = load_cfg(SRB2_CFG);
    solid = number(child(child(root, "PART", 0), "RESOURCE", 0), "amount");
    kspcore_confignode_release(root);
    {
        const double t = 2.0 * solid * density("SolidFuel") / ms;
        return (fs + fl) / (ms + ml) * log(m0 / (m0 - (ms + ml) * t));
    }
}

static void part_window_changes(const char* craft) {
    uint32_t engine[1], boosters[2], rcs[8], n, i;
    kspcore_part_field_control c;
    double m0, dv0, limiter0, before, used;
    int module, rcs_module;

    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(150);
    CHECK(parts_named("liquidEngine2", engine, 1) == 1 && parts_named("solidBooster.v2", boosters, 2) == 2);
    n = parts_named("RCSBlock.v2", rcs, 8);
    CHECK(n == 4);

    /* a solid booster's limiter is not offered in flight (throttleLocked, ModuleEngines.cs:1706-1710) */
    CHECK(field_module(boosters[0], "thrustPercentage", NULL, 0) < 0);
    module = field_module(engine[0], "thrustPercentage", NULL, 0);
    CHECK(module >= 0);
    c = control_of(engine[0], module, "thrustPercentage");
    limiter0 = craft_limiter(craft, "liquidEngine2");
    srb_limiter = craft_limiter(craft, "solidBooster.v2");
    printf("  the craft's limiters: LV-T45 %.0f %%, boosters %.0f %%\n", 100.0 * limiter0, 100.0 * srb_limiter);
    CHECK(c.kind == KSPCORE_PART_CONTROL_FLOAT_RANGE && c.value == 100.0 * limiter0 && c.min_value == 0.0 && c.max_value == 100.0 &&
          c.step == 0.5);
    /* refusals: no such field, a read-out, a module index out of range, an unknown part */
    c.struct_size = sizeof c;
    CHECK(kspcore_part_field(sim, engine[0], module, "nothing", &c) == 0);
    CHECK(kspcore_part_field(sim, engine[0], module, "fuelFlowGui", &c) == 0);
    CHECK(kspcore_part_field(sim, engine[0], 99, "thrustPercentage", &c) == 0);
    CHECK(kspcore_part_field(sim, 0, module, "thrustPercentage", &c) == 0);
    set_field(engine[0], module, "fuelFlowGui", 1.0); /* a refused change does nothing */

    m0 = stage_of(6)->start_mass;
    dv0 = stage_of(6)->dv_vac;
    printf("Kerbal 1-5 stage 6: %.4f t, dv %.2f m/s (reference %.2f)\n", m0, dv0, stage6_dv(limiter0, m0));
    CHECK(fabs(dv0 - stage6_dv(limiter0, m0)) < 1e-4 * dv0);

    set_field(engine[0], module, "thrustPercentage", 80.2); /* snaps to the step 0.5 */
    CHECK(control_of(engine[0], module, "thrustPercentage").value == 80.0);
    frames(150); /* DELTAV_VESSEL_EVENT_DELAY_SECS, then a full recalculation */
    printf("  limiter 80: dv %.2f m/s (reference %.2f)\n", stage_of(6)->dv_vac, stage6_dv(0.8, m0));
    CHECK(fabs(stage_of(6)->dv_vac - stage6_dv(0.8, m0)) < 1e-4 * dv0);
    CHECK(fabs(stage_of(6)->dv_vac - dv0) > 10.0);

    /* symmetry counterparts follow where the control says so: an RCS block's limiter (affectSymCounterparts = All), not its on / off
     * toggle (Editor only) */
    rcs_module = field_module(rcs[0], "thrustPercentage", NULL, 0);
    CHECK(rcs_module >= 0);
    set_field(rcs[0], rcs_module, "thrustPercentage", 70.0);
    for (i = 0; i < n; ++i) CHECK(control_of(rcs[i], rcs_module, "thrustPercentage").value == 70.0);
    c = control_of(rcs[0], rcs_module, "rcsEnabled");
    CHECK(c.kind == KSPCORE_PART_CONTROL_TOGGLE && c.value == 1.0);
    set_field(rcs[0], rcs_module, "rcsEnabled", 0.0);
    CHECK(control_of(rcs[0], rcs_module, "rcsEnabled").value == 0.0);
    for (i = 1; i < n; ++i) CHECK(control_of(rcs[i], rcs_module, "rcsEnabled").value == 1.0);

    /* the thrust: full throttle, ignition, the liquid propellant drains at 80 % of the flow */
    tap(KEY_Z);
    tap(KEY_SPACE);
    frames(50);
    before = liquid_mass();
    frames(100);
    used = before - liquid_mass();
    {
        const double flow = 0.8 * max_thrust(LIQUID_CFG) / (vacuum_isp_of(LIQUID_CFG) * G0);
        printf("  limiter 80, lit: %.5f t of liquid propellant in 2 s (reference %.5f)\n", used, flow * 2.0);
        CHECK(fabs(used - flow * 2.0) < flow * STEP);
    }
}

int main(int argc, char** argv) {
    start_game(argc, argv, "flightdata");
    game_root = argv[1];
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    enter_flight();
    frames(150);

    burn_follows();

    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    enter_flight();
    frames(150);
    window_data(part_named("solidBooster.sm.v2"));
    CHECK(argc > 6);
    part_window_changes(argv[6]);

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.flight_data: passed\n");
    return 0;
}
