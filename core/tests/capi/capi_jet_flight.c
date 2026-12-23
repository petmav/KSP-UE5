/*
 * WP-FIX-20 ctest capi.jet_flight: a stock jet (Aeris 3A: one JetEngine, the intakes MK1IntakeFuselage and radialEngineBody) through the C ABI, flown with keys and
 * looked at through the part window, as a player does.
 *
 *   runway    the intakes take in air at rest (their intakeSpeed), the engine runs, the aircraft takes off under its own power and climbs
 *   air speed ModuleResourceIntake.cs:211: intakeSpeed + the speed along the intake's forward; the air flow of the two intakes in the ratio of their areas and curves
 *   5 minutes the engine still runs and the aircraft holds its height
 *   closed    the "Close Intake" button of both: the engine is deprived of air (ModuleEngines.cs:561); a save keeps them closed; opened again, it runs again
 *   ceiling   the same flight put to 25 km by an edited save: "Flame-Out!", "Air combustion failed" (ModuleEngines.cs:1488, the flow under flameoutBar); at 12 km it runs
 *
 * Expected numbers are from the parts' cfgs and from the snapshot's speed and attitude, never from an intake's or engine's own fields.
 *
 * On the mirror, whose .mu files are empty, the parts are solid by their reduced models (data/aero_models, origins and sha256 in its MANIFEST.json), which the host
 * otherwise reads for transforms only: the drag cubes' boxes, its stand-in for a part without a model, reach below the wheels of an aircraft.
 *
 *   capi_jet_flight <game_root> <data_dir> <work dir> <saves_dir> <Aeris 3A.craft>
 */
#include "capi_mu_writer.h"

#define KEY_S 115 /* pitch up */
#define KEY_T 116 /* SAS */
#define KEY_W 119 /* pitch down */
#define KEY_Z 122 /* full throttle */
#define DEG (3.14159265358979323846 / 180.0)

static uint32_t engine, fuselage, nacelle; /* part ids */

/* the craft's ten kinds of parts: the game's file, the reduced one */
static const char* const models[][2] = {
    {"Command/mk1Cockpits/CockpitStandard.mu", "Mark1Cockpit__CockpitStandard.mu"},
    {"Aero/wingletAV-R8/model.mu", "R8winglet__model.mu"},
    {"Utility/ladderTelescopic/model.mu", "telescopicLadder__model.mu"},
    {"Wheel/LandingGear/GearSmall.mu", "SmallGearBay__GearSmall.mu"},
    {"Structural/mk1Parts/Nacelle2.mu", "radialEngineBody__Nacelle2.mu"},
    {"Structural/mk1Parts/IntakeFuselage.mu", "MK1IntakeFuselage__IntakeFuselage.mu"},
    {"Aero/wings/delta.mu", "deltaWing__delta.mu"},
    {"Aero/wings/elevon2.mu", "elevon2__elevon2.mu"},
    {"Aero/wings/elevon3.mu", "elevon3__elevon3.mu"},
    {"Engine/jetEngines/turboFanSize1.mu", "JetEngine__turboFanSize1.mu"},
};

static void copy(const char* from, const char* to) {
    char buffer[4096];
    size_t n;
    FILE *in = fopen(from, "rb"), *out = fopen(to, "wb");
    CHECK(in != NULL && out != NULL);
    while ((n = fread(buffer, 1, sizeof buffer, in)) > 0) CHECK(fwrite(buffer, 1, n, out) == n);
    fclose(in);
    fclose(out);
}

/* `dir` as the reduced_model_dir of kspcore_game_config: the colliders' models and the file that names them */
static void write_model_folder(const char* dir, const char* data_dir) {
    char from[1024], to[1024];
    size_t i;
    FILE* f;
    MAKE_DIR(dir);
    snprintf(to, sizeof to, "%s/mucollider_reference.json", dir);
    CHECK((f = fopen(to, "wb")) != NULL);
    fprintf(f, "{\"parts\": {");
    for (i = 0; i < sizeof models / sizeof models[0]; ++i)
        fprintf(f, "%s\n\"%u\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/%s\"}, \"reduced\": {\"file\": \"%s\"}}", i != 0 ? "," : "", (unsigned)i, models[i][0], models[i][1]);
    fprintf(f, "}}\n");
    fclose(f);
    for (i = 0; i < sizeof models / sizeof models[0]; ++i) {
        snprintf(from, sizeof from, "%s/aero_models/%s", data_dir, models[i][1]);
        snprintf(to, sizeof to, "%s/%s", dir, models[i][1]);
        copy(from, to);
    }
}

/* the text of a field in a part's window, "" when it is not shown */
static const char* field(uint32_t part, const char* module, const char* name) {
    kspcore_part_window_item items[64];
    static char text[256];
    size_t i, n = kspcore_part_window(sim, part, items, 64);
    text[0] = '\0';
    for (i = 0; i < n && i < 64; ++i)
        if (items[i].kind == KSPCORE_PART_ITEM_FIELD && strcmp(items[i].module_name, module) == 0 && strcmp(items[i].name, name) == 0) {
            snprintf(text, sizeof text, "%s", items[i].value_text);
            break;
        }
    return text;
}
static double engine_value(const char* name) { return atof(field(engine, "ModuleEnginesFX", name)); }
static double intake_value(uint32_t part, const char* name) { return atof(field(part, "ModuleResourceIntake", name)); }
static int reads(uint32_t part, const char* module, const char* key) { return strcmp(field(part, module, "status"), kspcore_game_localize(key, NULL)) == 0; }

/* the parts with an intake's or an engine's field in their window; the fuselage intake is known by its title */
static void find_parts(void) {
    const kspcore_snapshot_view* s = snap();
    const kspcore_vessel_state* v = active();
    const uint32_t first = v->first_part, count = v->part_count;
    uint32_t ids[256], i;
    int intakes = 0;
    CHECK(count > 10 && count < 256);
    for (i = 0; i < count; ++i) ids[i] = s->parts[first + i].id;
    engine = fuselage = nacelle = 0;
    for (i = 0; i < count; ++i) {
        if (field(ids[i], "ModuleEnginesFX", "finalThrust")[0] != '\0') engine = ids[i];
        if (field(ids[i], "ModuleResourceIntake", "status")[0] == '\0') continue;
        ++intakes;
        if (strcmp(kspcore_part_title(sim, ids[i]), kspcore_game_localize("#autoLOC_500733", NULL)) == 0) fuselage = ids[i];
        else nacelle = ids[i];
    }
    CHECK(engine != 0 && fuselage != 0 && nacelle != 0 && intakes == 2);
}

/* ---- the pilot ---------------------------------------------------------------------------------------------------------------------- */

/* the nose's angle over the horizon: a part's +Y is its top, the cockpit's top is the nose */
static double nose_angle(void) {
    const kspcore_vessel_state* v = active();
    const double x = v->root_rotation[0], y = v->root_rotation[1], z = v->root_rotation[2], w = v->root_rotation[3];
    const double nose[3] = {2.0 * (x * y - w * z), 1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z + w * x)};
    const double r = sqrt(v->com[0] * v->com[0] + v->com[1] * v->com[1] + v->com[2] * v->com[2]);
    return asin((nose[0] * v->com[0] + nose[1] * v->com[1] + nose[2] * v->com[2]) / r);
}
/* the angle between the nose and the flight path, without a sideslip */
static double attack(void) {
    const kspcore_vessel_state* v = active();
    return v->surface_speed > 1.0f ? nose_angle() - asin(fmax(-1.0, fmin(1.0, (double)v->vertical_speed / v->surface_speed))) : 0.0;
}

/* one frame with the nose steered to `want` (radians) by the pitch keys, ahead by its own rate */
static void steer(double want) {
    static int held;
    static double before;
    const double now = nose_angle(), rate = (now - before) / 0.02, ahead = want - now - 0.7 * rate;
    int32_t key;
    before = now;
    key = fabs(rate) > 2.0 ? held : ahead > 0.5 * DEG ? KEY_S : ahead < -0.5 * DEG ? KEY_W : 0; /* |rate| > 2: the first call after a load */
    held = key;
    {
        kspcore_input_frame in;
        static int32_t down_last;
        memset(&in, 0, sizeof in);
        in.struct_size = sizeof in;
        in.screen_width = 1280;
        in.screen_height = 720;
        in.has_focus = 1;
        real_time += 0.02f;
        in.real_time_since_startup = real_time;
        in.keys_held = &key;
        in.keys_held_count = key != 0;
        if (key != 0 && key != down_last) in.keys_down = &key, in.keys_down_count = 1;
        if (down_last != 0 && key != down_last) in.keys_up = &down_last, in.keys_up_count = 1;
        CHECK(kspcore_input_set_frame(sim, &in) == 1);
        CHECK(kspcore_frame(sim, 0.02) == 1);
        down_last = key;
        collect();
    }
}

/* n frames towards `height` and along it */
static void cruise(int n, double height) {
    int i;
    for (i = 0; i < n; ++i) {
        const kspcore_vessel_state* v = active();
        const double climb = fmax(-15.0, fmin(15.0, 0.05 * (height - v->altitude)));
        double want = nose_angle() + 0.25 * DEG * (climb - (double)v->vertical_speed);
        want = fmax(-8.0 * DEG, fmin(12.0 * DEG, want));
        steer(want);
    }
}

static void look(const char* when) {
    const kspcore_vessel_state* v = active();
    char thrust[64], status[128];
    snprintf(thrust, sizeof thrust, "%s", field(engine, "ModuleEnginesFX", "finalThrust"));
    snprintf(status, sizeof status, "%s", field(engine, "ModuleEnginesFX", "status"));
    printf("%-26s %7.1f m %6.1f m/s %6.1f m/s up, nose %5.1f deg, situation %d; engine %s (%s); air %.2f m/s %.2f U/s and %.2f m/s %.2f U/s\n", when, v->altitude,
           (double)v->surface_speed, (double)v->vertical_speed, nose_angle() / DEG, v->situation, thrust, status, intake_value(fuselage, "airSpeedGui"),
           intake_value(fuselage, "airFlow"), intake_value(nacelle, "airSpeedGui"), intake_value(nacelle, "airFlow"));
}

/* ---- the intakes' numbers ------------------------------------------------------------------------------------------------------------ */

/* mk1FuselageIntake.cfg:40-52 and engineBodyRadial.cfg:37-52: area, intakeSpeed, and the mach curves' first keys, (0, 0.9) and (0, 0.85) to (1, 1) */
#define FUSELAGE_AREA 0.0061
#define FUSELAGE_SPEED 12.0
#define NACELLE_AREA 0.005
#define NACELLE_SPEED 30.0
#define UNIT_SCALAR 0.4        /* ModuleResourceIntake.cs:45 */
#define AIR_UNIT_DENSITY 0.005 /* ResourcesGeneric.cfg IntakeAir */

/* a machCurve between its keys (0, at rest) and (1, 1), both with flat tangents: Unity's cubic; the next key is over what this aircraft reaches */
static double mach_curve(double rest, double mach) { return mach < 1.0 ? rest + (1.0 - rest) * (3.0 * mach * mach - 2.0 * mach * mach * mach) : 1.0; }

static void check_intakes(void) {
    const kspcore_vessel_state* v = active();
    const double along = (double)v->surface_speed * cos(attack()), mach = (double)v->mach;
    const double want_f = FUSELAGE_SPEED + along, want_n = NACELLE_SPEED + along;
    const double ratio = want_f * FUSELAGE_AREA * mach_curve(0.9, mach) / (want_n * NACELLE_AREA * mach_curve(0.85, mach));
    const double got_f = intake_value(fuselage, "airSpeedGui"), got_n = intake_value(nacelle, "airSpeedGui");
    const double flow_f = intake_value(fuselage, "airFlow"), flow_n = intake_value(nacelle, "airFlow");
    printf("    air speeds %.2f and %.2f, from the cfgs %.2f and %.2f; the flows' ratio %.4f, from the cfgs %.4f\n", got_f, got_n, want_f, want_n, flow_f / flow_n, ratio);
    CHECK(fabs(got_f - want_f) < 0.01 * want_f);
    CHECK(fabs(got_n - want_n) < 0.01 * want_n);
    CHECK(fabs(flow_f / flow_n - ratio) < 0.01 * ratio);
}

/* ---- a flight put to another height ---------------------------------------------------------------------------------------------------- */

/* the vessel of `from` at `height` with the same surface speed, level: the high point of its orbit; written to `to` */
static void put_to_height(const char* from, const char* to, int32_t id, double height, double speed) {
    const double mu = 3.5316e12, r = 600000.0 + height, v = speed + 2.0 * 3.14159265358979 / 21549.425 * r;
    const double sma = 1.0 / (2.0 / r - v * v / mu);
    kspcore_confignode *root = load_save(from), *node = vessel_node(root, id, NULL), *o;
    CHECK(node != NULL);
    o = child(node, "ORBIT", 0);
    set_number(o, "SMA", sma);
    set_number(o, "ECC", r / sma - 1.0);
    set_number(o, "MNA", 3.14159265358979323846);
    set_number(node, "alt", height);
    store_save(root, to);
    kspcore_confignode_release(root);
}

static void press_button(uint32_t part, const char* name) { command(KSPCORE_CMD_PART_EVENT, (int)part, 0, 0.0, 0.0, name); }

int main(int argc, char** argv) {
    int i;
    double speed, height, lift_off_speed = 0.0, lift_off_time = 0.0, thrust;
    int32_t id;
    CHECK(argc == 6);
    write_model_folder(argv[3], argv[2]);
    start_game(argc, argv, "jet");
    CHECK(kspcore_game_launch_craft(sim, argv[5], "Runway") == 1);
    enter_flight();
    frames(100);
    find_parts();
    id = active()->id;

    /* ---- at rest: air by the intakes' own intakeSpeed. The air at the runway (70 m) by Kerbin's curves (harness/golden/serialized/celestial_bodies.serialized.json):
     * 101.325 - 0.015 * 70 kPa; 288.15 - 0.0081 * 70 K, and at the equator 17 K more, by day up to another 9 K (CelestialBody.cs:914): 304.6 to 313.6 K. Density
     * p * 0.0289644 / (8.31447 * T) (CelestialBody.cs:430): 1.114 to 1.147 kg/m3 */
    look("on the runway");
    CHECK(reads(fuselage, "ModuleResourceIntake", "#autoLOC_235936"));
    {
        const double got = intake_value(fuselage, "airFlow"), per_density = FUSELAGE_SPEED * UNIT_SCALAR * FUSELAGE_AREA * 0.9 / AIR_UNIT_DENSITY;
        printf("    the fuselage intake at rest: %.2f U/s, from its cfg %.2f to %.2f\n", got, 1.114 * per_density, 1.147 * per_density);
        CHECK(got > 1.113 * per_density && got < 1.148 * per_density);
    }

    /* ---- the take-off */
    height = active()->altitude;
    tap(KEY_T);
    tap(KEY_Z);
    tap(KEY_SPACE);
    for (i = 0; i < 3000 && active()->altitude < height + 100.0; ++i) {
        const kspcore_vessel_state* v = active();
        if (v->situation == 8 && lift_off_speed == 0.0) {
            lift_off_speed = v->surface_speed;
            lift_off_time = 0.02 * i;
        }
        if (v->surface_speed > 70.0f) steer(10.0 * DEG);
        else frames(1);
    }
    look("100 m over the runway");
    printf("    lift-off after %.1f s at %.1f m/s\n", lift_off_time, lift_off_speed);
    CHECK(active()->altitude >= height + 100.0);
    CHECK(lift_off_speed > 60.0 && lift_off_speed < 110.0);
    find_parts();

    /* ---- five minutes */
    for (i = 0; i < 10; ++i) {
        char when[32];
        cruise(1500, 2500.0);
        snprintf(when, sizeof when, "%d s", 30 * (i + 1));
        look(when);
        CHECK(reads(engine, "ModuleEnginesFX", "#autoLOC_219034"));
        CHECK(engine_value("finalThrust") > 20.0);
        check_intakes();
    }
    CHECK(fabs(active()->altitude - 2500.0) < 150.0);
    speed = active()->surface_speed;
    thrust = engine_value("finalThrust");
    CHECK(speed > 100.0);
    save("cruise");

    /* ---- both intakes closed: no air, the engine is deprived; a save keeps them closed; open again */
    press_button(fuselage, "Deactivate");
    cruise(100, 2500.0);
    look("one intake closed");
    CHECK(reads(fuselage, "ModuleResourceIntake", "#autoLOC_8005416"));
    CHECK(!reads(nacelle, "ModuleResourceIntake", "#autoLOC_8005416"));
    press_button(nacelle, "Deactivate");
    cruise(400, 2500.0);
    look("both closed");
    CHECK(engine_value("finalThrust") == 0.0);
    CHECK(reads(engine, "ModuleEnginesFX", "#autoLOC_219016")); /* "Flame-Out!" (ModuleEngines.cs:512) */
    save("closed");
    fly("closed", -1);
    cruise(100, 2500.0);
    find_parts();
    look("a save of it, loaded");
    CHECK(reads(fuselage, "ModuleResourceIntake", "#autoLOC_8005416") && reads(nacelle, "ModuleResourceIntake", "#autoLOC_8005416"));
    CHECK(engine_value("finalThrust") == 0.0);
    press_button(fuselage, "Activate");
    press_button(nacelle, "Activate");
    cruise(1000, 2500.0);
    look("open again");
    CHECK(reads(engine, "ModuleEnginesFX", "#autoLOC_219034"));
    CHECK(engine_value("finalThrust") > 0.8 * thrust);

    /* ---- over the engine's ceiling: Kerbin's air at 25 km is under 1 % of sea level, atmCurve (jetEngineBasic.cfg: 1.187 near 0) then under flameoutBar 0.02 */
    put_to_height("cruise", "high", id, 25000.0, speed);
    fly("high", -1);
    find_parts();
    tap(KEY_Z);
    frames(100);
    look("at 25 km");
    CHECK(active()->altitude > 24000.0);
    CHECK(reads(engine, "ModuleEnginesFX", "#autoLOC_219016"));
    CHECK(strcmp(field(engine, "ModuleEnginesFX", "statusL2"), kspcore_game_localize("#autoLOC_220370", NULL)) == 0);
    CHECK(engine_value("finalThrust") == 0.0);
    put_to_height("cruise", "lower", id, 12000.0, speed);
    fly("lower", -1);
    find_parts();
    tap(KEY_Z);
    frames(100);
    look("at 12 km");
    CHECK(reads(engine, "ModuleEnginesFX", "#autoLOC_219034"));
    CHECK(engine_value("finalThrust") > 5.0);

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("OK\n");
    return 0;
}
