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
 *   capi_flight_data <game_root> <data_dir> <reduced_model_dir> <saves_dir> <jumping_flea_craft>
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
static double vacuum_isp(const char* rel) {
    kspcore_confignode* root = load_cfg(rel);
    const kspcore_confignode* part = child(root, "PART", 0);
    double isp = 0.0;
    int i;
    for (i = 0;; ++i) {
        const kspcore_confignode* m = child(part, "MODULE", i);
        if (strcmp(text_of(m, "name"), "ModuleEngines") != 0) continue;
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

int main(int argc, char** argv) {
    start_game(argc, argv, "flightdata");
    game_root = argv[1];
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    enter_flight();
    frames(150);

    burn_follows();

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.flight_data: passed\n");
    return 0;
}
