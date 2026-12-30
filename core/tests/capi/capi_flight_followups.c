/*
 * WP-UE-02e: the game host's follow-ups through the C ABI, on Kerbal 1 (no launch clamps).
 *   1. kspcore_game_save in the middle of a flight writes the flight's state (GamePersistence.SaveGame, GamePersistence.cs:8-22):
 *      the file agrees with the snapshot and the resource panel, and the vessel flown again from it has that state;
 *   3. switching to a vessel that is not loaded: KSP's refusals (FlightGlobals.cs:967-1012, FocusObject.cs:46-58) and the switch
 *      itself, a save and a new flight scene;
 *   5. camera angles: written to the save; a flight scene starts at FlightCamera.Startup's (FlightCamera.cs:301-309);
 *   6. the part window's resource rows and flow toggle against the save's RESOURCE nodes.
 *
 *   capi_flight_followups <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft>
 */
#include "capi_followups_common.h"
#include "capi_craft.h"

#define CMD_WAIT 30

typedef struct flight_state_now {
    double ut, com[3], altitude;
    int32_t situation, stage;
    uint32_t parts;
    double liquid, oxidizer, electric;
} flight_state_now;

/* the units of `name` over the loaded parts of the active vessel, through the part window's rows */
static double window_total(const char* name) {
    static uint32_t ids[512];
    kspcore_part_resource rows[16];
    const kspcore_snapshot_view* s = snap();
    uint32_t n = 0, i;
    size_t k, count;
    double total = 0.0;
    for (i = 0; i < s->part_count && n < 512; ++i)
        if (s->parts[i].vessel_id == s->frame.active_vessel_id) ids[n++] = s->parts[i].id;
    for (i = 0; i < n; ++i) {
        count = kspcore_part_resources(sim, ids[i], rows, 16);
        CHECK(count <= 16);
        for (k = 0; k < count; ++k)
            if (strcmp(rows[k].name, name) == 0) total += rows[k].amount;
    }
    return total;
}

static flight_state_now read_now(void) {
    flight_state_now s;
    const kspcore_vessel_state* v = active();
    s.ut = snap()->frame.ut;
    body_fixed(v->root_position, s.com);
    s.altitude = v->altitude;
    s.situation = v->situation;
    s.stage = kspcore_view_staging(sim)->current_stage;
    s.parts = v->part_count;
    s.liquid = window_total("LiquidFuel");
    s.oxidizer = window_total("Oxidizer");
    s.electric = window_total("ElectricCharge");
    return s;
}

/* every row of every part of the active vessel against the save's node; flow toggle of `name` set to `open` */
static int check_rows_and_toggle(const kspcore_confignode* v, const char* name, int open) {
    static uint32_t ids[512];
    kspcore_part_resource rows[16];
    const kspcore_snapshot_view* s = snap();
    uint32_t n = 0, i;
    size_t k, count;
    int toggled = 0, seen_rows = 0;
    for (i = 0; i < s->part_count && n < 512; ++i)
        if (s->parts[i].vessel_id == s->frame.active_vessel_id) ids[n++] = s->parts[i].id;
    for (i = 0; i < n; ++i) {
        count = kspcore_part_resources(sim, ids[i], rows, 16);
        for (k = 0; k < count && k < 16; ++k) {
            if (v != NULL) {
                const kspcore_confignode* node = part_resource_node(v, ids[i], rows[k].name);
                CHECK(node != NULL);
                CHECK(rows[k].struct_size == sizeof rows[k]);
                CHECK(fabs(rows[k].amount - number(node, "amount")) <= 1e-9);
                CHECK(fabs(rows[k].max_amount - number(node, "maxAmount")) <= 1e-9);
                CHECK(((rows[k].flags & KSPCORE_PART_RESOURCE_FLOW_ON) != 0) == (strcmp(text_of(node, "flowState"), "True") == 0));
                CHECK(rows[k].title != NULL && rows[k].title[0] != '\0' && rows[k].title[0] != '#');
                ++seen_rows;
            }
        }
    }
    /* the toggles run frames (a booster burns on): every row has been compared before the first */
    for (i = 0; i < n; ++i) {
        count = kspcore_part_resources(sim, ids[i], rows, 16);
        for (k = 0; k < count && k < 16; ++k)
            if (strcmp(rows[k].name, name) == 0) {
                /* the fuels have a flow mode (ResourcesGeneric.cfg), so the row has the toggle */
                CHECK((rows[k].flags & KSPCORE_PART_RESOURCE_FLOW_BUTTON) != 0);
                command(KSPCORE_CMD_PART_RESOURCE_FLOW, (int)ids[i], open, 0.0, 0.0, name);
                CHECK(kspcore_part_resources(sim, ids[i], rows, 16) == count);
                CHECK(((rows[k].flags & KSPCORE_PART_RESOURCE_FLOW_ON) != 0) == (open != 0));
                ++toggled;
            }
    }
    CHECK(v == NULL || seen_rows > 0);
    return toggled;
}

/* resource_total without the hidden buffers of the engines' alternators (isVisible = False), which the window leaves out as KSP's does
 * (UIPartActionWindow.cs:1033); they are filled since the alternators run (WP-28c) */
static double visible_total(const kspcore_confignode* v, const char* name) {
    const kspcore_confignode *p, *r;
    double total = 0.0;
    int i, j;
    for (i = 0; (p = kspcore_confignode_get_node(v, "PART", i)) != NULL; ++i)
        for (j = 0; (r = kspcore_confignode_get_node(p, "RESOURCE", j)) != NULL; ++j)
            if (strcmp(text_of(r, "name"), name) == 0 && strcmp(text_of(r, "isVisible"), "True") == 0) total += number(r, "amount");
    return total;
}

static void check_file_is_state(const char* file, const flight_state_now* now, const char* situation) {
    kspcore_confignode* root = load_save(file);
    const kspcore_confignode* v = vessel_node(root, snap()->frame.active_vessel_id, NULL);
    CHECK(v != NULL);
    /* Game.Updated(LOADING): the scene a plain save is written with is the space centre (Game.cs:381) */
    CHECK(strcmp(text_of(child(root, "GAME", 0), "scene"), "5") == 0);
    CHECK(fabs(number(flight_state(root), "UT") - now->ut) < 1e-9);
    CHECK(strcmp(text_of(v, "sit"), situation) == 0);
    CHECK((int)number(v, "stg") == now->stage);
    CHECK((uint32_t)part_nodes(v) == now->parts);
    printf("%s: ut %.6f stg %d parts %d met %.6f lct %.6f LiquidFuel %.6f (window %.6f) Oxidizer %.6f ElectricCharge %.6f\n", file, now->ut,
           now->stage, part_nodes(v), number(v, "met"), number(v, "lct"), resource_total(v, "LiquidFuel"), now->liquid,
           resource_total(v, "Oxidizer"), resource_total(v, "ElectricCharge"));
    CHECK(fabs(resource_total(v, "LiquidFuel") - now->liquid) < 1e-6);
    CHECK(fabs(resource_total(v, "Oxidizer") - now->oxidizer) < 1e-6);
    CHECK(fabs(visible_total(v, "ElectricCharge") - now->electric) < 1e-6);
    kspcore_confignode_release(root);
}

int main(int argc, char** argv) {
    kspcore_confignode *root, *other;
    const kspcore_confignode* v;
    flight_state_now before, after;
    kspcore_camera_info cam;
    int32_t a_id, b_id;
    int b_index, a_index, b_parts, a_parts;
    double met, sma, lat, lon, alt, full_liquid, lct;
    uint32_t decoupler;

    start_game(argc, argv, "follow");
    make_orbit_save(argv[5]);

    /* ---- on the pad: a landed position survives the save --------------------------------------------------------------- */
    fly("quicksave", -1);
    frames(60);
    command(KSPCORE_CMD_CAMERA_SET_ANGLES, 0, 0, 0.5, 1.2, NULL);
    frames(2);
    before = read_now();
    save("pad");
    check_file_is_state("pad", &before, "PRELAUNCH");
    root = load_save("pad");
    v = vessel_node(root, active()->id, NULL);
    lat = number(v, "lat");
    lon = number(v, "lon");
    alt = number(v, "alt");
    /* the launch pad of the KSC (the stock capture harness/captures/out2/terrain_height.json stands at -0.0972, -74.5577) */
    CHECK(fabs(lat + 0.0972) < 0.01 && fabs(lon + 74.5577) < 0.01);
    CHECK(fabs(number(v, "cPch") - 0.5) < 1e-6 && fabs(number(v, "cHdg") - 1.2) < 1e-6);
    kspcore_confignode_release(root);
    fly("pad", -1);
    after = read_now();
    printf("pad: flown again %.6f m from the saved position, altitude %+.9f m\n", dist3(before.com, after.com), after.altitude - before.altitude);
    CHECK(after.ut == before.ut && after.parts == before.parts && after.situation == before.situation);
    CHECK(dist3(before.com, after.com) < 0.05 && fabs(after.altitude - before.altitude) < 0.05);
    frames(10);
    /* (the staging view is built by the flight's first frame, so the stage is read after it) */
    CHECK(kspcore_view_staging(sim)->current_stage == before.stage);
    /* FlightCamera.Startup runs after FlightGlobals.ready, which is after Vessel.MakeActive restored the vessel's angles: every flight
     * scene starts at pitch 0.2, heading 0.3 whatever the save holds */
    cam.struct_size = sizeof cam;
    CHECK(kspcore_camera_get(sim, &cam) == 1 && cam.valid == 1);
    printf("camera after the load: pitch %.7f heading %.7f\n", cam.pitch, cam.heading);
    CHECK(fabs(cam.pitch - 0.2f) < 1e-6 && fabs(cam.heading - 0.3f) < 1e-6);

    /* ---- in orbit, after a burn ---------------------------------------------------------------------------------------- */
    fly("orbit", -1);
    frames(50);
    full_liquid = window_total("LiquidFuel");
    CHECK(full_liquid > 0.0);
    tap(KEY_SPACE); /* the first stage: the engine */
    command(KSPCORE_CMD_THROTTLE, 0, 0, 1.0, 0.0, NULL);
    frames(200);
    command(KSPCORE_CMD_THROTTLE, 0, 0, 0.0, 0.0, NULL);
    frames(50);
    before = read_now();
    CHECK(before.liquid < full_liquid - 1.0);
    save("mid");
    check_file_is_state("mid", &before, "ORBITING");
    root = load_save("mid");
    other = load_save("orbit");
    v = vessel_node(root, active()->id, NULL);
    met = number(v, "met");
    lct = number(v, "lct");
    sma = number(child(v, "ORBIT", 0), "SMA");
    /* mission time runs from the launch time the vessel carries (Vessel.cs:3430-3438 missionTime += fixedDeltaTime from the launch) */
    CHECK(met > 4.0 && fabs(met - (before.ut - lct)) < 1.5);
    printf("burn: SMA %.3f m -> %.3f m, LiquidFuel %.3f -> %.3f\n",
           number(child(vessel_node(other, active()->id, NULL), "ORBIT", 0), "SMA"), sma, full_liquid, before.liquid);
    CHECK(fabs(sma - 800000.0) > 100.0);
    kspcore_confignode_release(root);
    kspcore_confignode_release(other);

    fly("mid", -1);
    after = read_now();
    printf("mid: flown again %.6f m from the saved position, stage %d, parts %u\n", dist3(before.com, after.com), kspcore_view_staging(sim)->current_stage, after.parts);
    CHECK(after.ut == before.ut && after.parts == before.parts && after.situation == before.situation);
    CHECK(dist3(before.com, after.com) < 1.0);
    CHECK(fabs(window_total("LiquidFuel") - before.liquid) < 1e-6 && fabs(window_total("Oxidizer") - before.oxidizer) < 1e-6);
    frames(1);
    CHECK(kspcore_view_staging(sim)->current_stage == before.stage);
    CHECK(fabs(window_total("LiquidFuel") - before.liquid) < 1e-6);
    save("mid_again");
    root = load_save("mid_again");
    v = vessel_node(root, active()->id, NULL);
    CHECK(fabs(number(child(v, "ORBIT", 0), "SMA") - sma) < 1e-5 * sma);
    CHECK(fabs(number(v, "met") - met) < 0.05);
    kspcore_confignode_release(root);

    /* ---- the part window's resources ----------------------------------------------------------------------------------- */
    frames(5);
    save("rows");
    root = load_save("rows");
    CHECK(check_rows_and_toggle(vessel_node(root, active()->id, NULL), "LiquidFuel", 0) > 0);
    kspcore_confignode_release(root);
    full_liquid = window_total("LiquidFuel");
    command(KSPCORE_CMD_THROTTLE, 0, 0, 1.0, 0.0, NULL);
    frames(100);
    CHECK(fabs(window_total("LiquidFuel") - before.liquid) < 1e-6); /* a closed tank gives nothing */
    command(KSPCORE_CMD_THROTTLE, 0, 0, 0.0, 0.0, NULL);
    save("closed");
    root = load_save("closed");
    {
        const kspcore_confignode *p, *r;
        int i, j, closed = 0;
        v = vessel_node(root, active()->id, NULL);
        for (i = 0; (p = kspcore_confignode_get_node(v, "PART", i)) != NULL; ++i)
            for (j = 0; (r = kspcore_confignode_get_node(p, "RESOURCE", j)) != NULL; ++j)
                if (strcmp(text_of(r, "name"), "LiquidFuel") == 0) {
                    CHECK(strcmp(text_of(r, "flowState"), "False") == 0);
                    ++closed;
                }
        CHECK(closed > 0);
    }
    kspcore_confignode_release(root);
    check_rows_and_toggle(NULL, "LiquidFuel", 1);
    command(KSPCORE_CMD_THROTTLE, 0, 0, 1.0, 0.0, NULL);
    frames(100);
    command(KSPCORE_CMD_THROTTLE, 0, 0, 0.0, 0.0, NULL);
    CHECK(window_total("LiquidFuel") < before.liquid - 0.5);

    /* kspcore_game_resume_flight is QuickSaveLoad.quickLoad: a save of the space centre scene goes there (QuickSaveLoad.cs:315) */
    n_seen = 0;
    CHECK(kspcore_game_resume_flight(sim, save_folder, "mid") == 1);
    frames(1);
    CHECK(requested_scene() == KSPCORE_SCENE_SPACECENTER);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_SPACECENTER) == 1);
    CHECK(kspcore_game_fly_vessel(sim, save_folder, "mid", 99) == 0);
    CHECK(kspcore_game_fly_vessel(sim, save_folder, "no_such_file", 0) == 0);

    /* ---- a vessel beyond the physics bubble ---------------------------------------------------------------------------- */
    fly("orbit", -1);
    frames(50);
    a_id = active()->id;
    decoupler = part_with_button(a_id, "Decouple", 0);
    CHECK(decoupler != 0);
    command(KSPCORE_CMD_PART_EVENT, (int)decoupler, 0, 0.0, 0.0, "Decouple");
    frames(20);
    CHECK(craft_in(snap()) == 2);
    b_id = craft_at(snap(), 0)->id == a_id ? craft_at(snap(), 1)->id : craft_at(snap(), 0)->id;
    save("split");
    root = load_save("split");
    /* 0.1 rad behind the active vessel on the same circle: 80 km, far outside the load range */
    v = vessel_node(root, b_id, &b_index);
    CHECK(v != NULL);
    b_parts = part_nodes(v);
    CHECK(vessel_node(root, a_id, &a_index) != NULL);
    a_parts = part_nodes(vessel_node(root, a_id, NULL));
    put_into_orbit(vessel_node(root, b_id, NULL), 1, 800000.0, -0.1);
    put_into_orbit(vessel_node(root, a_id, NULL), 1, 800000.0, 0.0);
    store_save(root, "far");
    {
        kspcore_confignode* params = child(child(child(root, "GAME", 0), "PARAMETERS", 0), "FLIGHT", 0);
        set_value(params, "CanSwitchVesselsFar", "False");
        store_save(root, "far_locked");
    }
    kspcore_confignode_release(root);

    /* CanSwitchVesselsFar off: FocusObject.cs:55 */
    fly("far_locked", a_index);
    frames(CMD_WAIT);
    CHECK(active()->id == a_id && vessel(b_id) != NULL && vessel(b_id)->part_count == 0);
    n_seen = 0;
    command(KSPCORE_CMD_SET_ACTIVE_VESSEL, b_id, 0, 0.0, 0.0, NULL);
    CHECK(has_message("#autoLOC_465647") && requested_scene() < 0 && active()->id == a_id);

    /* FlightGlobals.ClearToSave (asked at FlightGlobals.cs:985): in the atmosphere the switch is refused */
    root = load_save("far");
    put_into_orbit(vessel_node(root, a_id, NULL), 1, 650000.0, 0.0);
    store_save(root, "far_air");
    kspcore_confignode_release(root);
    fly("far_air", a_index);
    frames(CMD_WAIT);
    CHECK(active()->id == a_id && active()->situation == 8); /* FLYING */
    n_seen = 0;
    command(KSPCORE_CMD_SET_ACTIVE_VESSEL, b_id, 0, 0.0, 0.0, NULL);
    CHECK(has_message("#autoLOC_6002346") && requested_scene() < 0 && active()->id == a_id);

    /* in orbit it goes through, throttle up or not: ClearToSave has no throttle test */
    fly("far", a_index);
    frames(CMD_WAIT);
    CHECK(active()->id == a_id && active()->part_count == (uint32_t)a_parts);
    CHECK(vessel(b_id) != NULL && vessel(b_id)->part_count == 0);
    command(KSPCORE_CMD_THROTTLE, 0, 0, 1.0, 0.0, NULL);
    n_seen = 0;
    command(KSPCORE_CMD_SET_ACTIVE_VESSEL, b_id, 0, 0.0, 0.0, NULL);
    CHECK(requested_scene() == KSPCORE_SCENE_FLIGHT);
    /* "persistent" is saved before the new scene (FlightGlobals.cs:998); it passes FLIGHT, but Game.Updated writes SPACECENTER while
     * CanLeaveToSpaceCenter (Game.cs:381) */
    root = load_save("persistent");
    CHECK(strcmp(text_of(child(root, "GAME", 0), "scene"), "5") == 0);
    CHECK((int)number(flight_state(root), "activeVessel") == a_index);
    sma = number(child(vessel_node(root, b_id, NULL), "ORBIT", 0), "SMA");
    kspcore_confignode_release(root);
    enter_flight();
    frames(CMD_WAIT);
    CHECK(active()->id == b_id && active()->part_count == (uint32_t)b_parts);
    CHECK(vessel(a_id) != NULL && vessel(a_id)->part_count == 0);
    save("switched");
    root = load_save("switched");
    CHECK(fabs(number(child(vessel_node(root, b_id, NULL), "ORBIT", 0), "SMA") - sma) < 1e-5 * sma);
    CHECK(part_nodes(vessel_node(root, a_id, NULL)) == a_parts && part_nodes(vessel_node(root, b_id, NULL)) == b_parts);
    kspcore_confignode_release(root);
    printf("switch to the far vessel: %d parts flown, %d parts left 80 km away\n", b_parts, a_parts);

    /* a vessel made by decoupling has its own orbit from the frame after the separation (its OrbitDriver.Start, OrbitDriver.cs:98-117): in
     * a circular orbit its semi-major axis and altitude are the parent's to within the ejection impulse, and it keeps being tracked */
    fly("orbit", -1);
    frames(5);
    a_id = active()->id;
    command(KSPCORE_CMD_PART_EVENT, (int)part_with_button(a_id, "Decouple", 0), 0, 0.0, 0.0, "Decouple");
    CHECK(craft_in(snap()) == 2);
    frames(1);
    {
        int k, j;
        for (k = 0; k < 2; ++k) {
            const kspcore_confignode* v;
            double sma_active = 0.0, sma_other = 0.0, alt_active = 0.0, alt_other = 0.0;
            save("separated");
            root = load_save("separated");
            for (j = 0; (v = kspcore_confignode_get_node(flight_state(root), "VESSEL", j)) != NULL; ++j) {
                const int other = (int32_t)(uint32_t)strtoul(text_of(v, "persistentId"), NULL, 10) != a_id;
                *(other ? &sma_other : &sma_active) = number(child(v, "ORBIT", 0), "SMA");
                *(other ? &alt_other : &alt_active) = number(v, "alt");
            }
            kspcore_confignode_release(root);
            CHECK(sma_active > 790000.0 && sma_other > 790000.0 && fabs(sma_other - sma_active) < 500.0);
            CHECK(alt_other > 190000.0 && fabs(alt_other - alt_active) < 20.0);
            printf("separation + %d frames: SMA %.1f / %.1f m, altitude %.1f / %.1f m\n", 1 + 60 * k, sma_active, sma_other, alt_active, alt_other);
            frames(60);
        }
    }

    /* a new game drops every vessel of the flight from the snapshot */
    CHECK(craft_in(snap()) == 2);
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "fresh") == 1);
    frames(1);
    CHECK(craft_in(snap()) == 0 && snap()->part_count == 0);
    printf("new game: no vessel left in the snapshot\n");

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_flight_followups: ok\n");
    return 0;
}
