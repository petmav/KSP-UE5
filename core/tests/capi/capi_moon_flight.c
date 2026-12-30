/*
 * WP-FIX-10: flights that start away from Kerbin, through the C ABI. Every situation is a quicksave whose vessel node is written the way
 * KSP's own code writes a new vessel (ProtoVessel.CreateVesselNode, ProtoVessel.cs:848-901: hgt -1, nrm up, PQSMin / PQSMax 0,
 * skipGroundPositioning False, vesselSpawning True), with the position, attitude and orbit of tools/wpfix10/moon_flight_reference.py --cases.
 * The flight is dumped, saved in the middle and flown again from that save; the reference script judges the dump against its own two-body
 * and rotation calculation.
 *
 * The descent is flown down to the ground by a scripted pilot (the navball's retrograde hold and the throttle).
 *
 *   capi_moon_flight <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft> <cases.tsv> <dump.tsv> [<case name prefix> ...]
 */
#include <time.h>

#include "capi_followups_common.h"

typedef struct flight_case {
    char name[64], kind[16];
    double ut;
    int ref, frames, every, warp;
    double lat, lon, alt, rot[4];
    double sma, ecc, inc, lpe, lan, mna, eph;
} flight_case;

static FILE* dump;

static double now_ms(void) {
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}

static int read_case(FILE* f, flight_case* c) {
    char line[2048];
    while (fgets(line, sizeof line, f) != NULL) {
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
        CHECK(sscanf(line, "%63s %15s %lf %d %d %d %d %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf", c->name, c->kind, &c->ut, &c->ref,
                     &c->frames, &c->every, &c->warp, &c->lat, &c->lon, &c->alt, &c->rot[0], &c->rot[1], &c->rot[2], &c->rot[3], &c->sma, &c->ecc,
                     &c->inc, &c->lpe, &c->lan, &c->mna, &c->eph) == 21);
        return 1;
    }
    return 0;
}

/* the vessel of `file` in the situation `c`, as `out` */
static void write_case_save(const char* file, int32_t id, const flight_case* c, const char* out) {
    kspcore_confignode* root = load_save(file);
    kspcore_confignode* v = vessel_node(root, id, NULL);
    kspcore_confignode* o;
    const int landed = strcmp(c->kind, "landed") == 0;
    char text[256];
    CHECK(v != NULL);
    set_number(flight_state(root), "UT", c->ut);
    set_value(v, "sit", landed ? "LANDED" : "ORBITING");
    set_value(v, "landed", landed ? "True" : "False");
    set_value(v, "splashed", "False");
    set_value(v, "landedAt", "");
    set_value(v, "displaylandedAt", "");
    set_value(v, "skipGroundPositioning", "False");
    set_value(v, "vesselSpawning", "True");
    set_number(v, "lct", c->ut);
    set_number(v, "lastUT", c->ut);
    set_number(v, "lat", c->lat);
    set_number(v, "lon", c->lon);
    set_number(v, "alt", c->alt);
    set_value(v, "hgt", "-1");
    set_value(v, "nrm", "0,1,0");
    snprintf(text, sizeof text, "%.9g,%.9g,%.9g,%.9g", c->rot[0], c->rot[1], c->rot[2], c->rot[3]);
    set_value(v, "rot", text);
    set_value(v, "PQSMin", "0");
    set_value(v, "PQSMax", "0");
    o = child(v, "ORBIT", 0);
    set_number(o, "SMA", c->sma);
    set_number(o, "ECC", c->ecc);
    set_number(o, "INC", c->inc);
    set_number(o, "LPE", c->lpe);
    set_number(o, "LAN", c->lan);
    set_number(o, "MNA", c->mna);
    set_number(o, "EPH", c->eph);
    set_number(o, "REF", c->ref);
    store_save(root, out);
    kspcore_confignode_release(root);
}

static void put(const double* v, int n) {
    int i;
    for (i = 0; i < n; ++i) fprintf(dump, "\t%.17g", v[i]);
}

static void sample(const char* name, int phase, int frame) {
    const kspcore_snapshot_view* s = snap();
    const kspcore_vessel_state* v = active();
    double rot[4];
    uint32_t i;
    int k;
    for (k = 0; k < 4; ++k) rot[k] = v->root_rotation[k];
    fprintf(dump, "S\t%s\t%d\t%d\t%.17g\t%d\t%d\t%u\t%d\t%u", name, phase, frame, s->frame.ut, s->frame.dominant_body_id, s->frame.frame_kind, v->flags,
            v->situation, v->part_count);
    put(v->com, 3);
    put(v->root_position, 3);
    put(rot, 4);
    put(s->sun.planetarium_rotation, 4);
    fprintf(dump, "\n");
    for (i = 0; i < s->body_count; ++i) {
        fprintf(dump, "B\t%s\t%d\t%d\t%.17g\t%d", name, phase, frame, s->frame.ut, s->bodies[i].id);
        put(s->bodies[i].position, 3);
        put(s->bodies[i].rotation, 4);
        fprintf(dump, "\n");
    }
}

static void run(const flight_case* c, int phase, const char* file) {
    double t = now_ms(), start[3], now[3];
    int i;
    fly(file, -1);
    sample(c->name, phase, 0);
    body_fixed(active()->root_position, start);
    if (c->warp > 0) {
        frames(5);
        for (i = 0; i < c->warp; ++i) tap(46);
    }
    for (i = 1; i <= c->frames; ++i) {
        frames(1);
        if (i % c->every == 0) sample(c->name, phase, i);
    }
    body_fixed(active()->root_position, now);
    printf("%-16s %d: %d frames, %.1f s: body %d frame %d situation %d flags %u parts %u altitude %.2f, moved over the ground %.4f m, warp %.0f\n", c->name,
           phase, c->frames, (now_ms() - t) / 1000.0, snap()->frame.dominant_body_id, snap()->frame.frame_kind, active()->situation, active()->flags,
           active()->part_count, active()->altitude, dist3(start, now), (double)snap()->frame.warp_rate);
}

/* ---- a powered descent ------------------------------------------------------------------------------------------------------- */

#define SAS_STABILITY 0  /* VesselAutopilot.AutopilotMode */
#define SAS_RETROGRADE 2
#define GROUP_GEAR 2     /* KSPActionGroup.Gear */

static double radar(void) {
    const kspcore_readouts_view* r = kspcore_view_readouts(sim);
    CHECK(r != NULL && r->valid && r->altimeter_mode == 2);
    return r->altitude_value;
}

/* the speed over the ground from two body-fixed positions a frame apart; `down` its part towards the centre */
static double ground_speed(const double* before, const double* now, double* down) {
    const double r0 = sqrt(before[0] * before[0] + before[1] * before[1] + before[2] * before[2]);
    const double r1 = sqrt(now[0] * now[0] + now[1] * now[1] + now[2] * now[2]);
    *down = (r0 - r1) / 0.02;
    return dist3(before, now) / 0.02;
}

/* Flies the case down to the ground: free fall, a save and a resume on the way, then a burn against the motion over the ground whose speed
 * goal is that of a constant 1.5 m/s^2 (the Mun: 1.63) down to 1 m/s at the legs. Phases 1 and 2: the fall before and after the save. */
static void descend(const flight_case* c) {
    const kspcore_flight_view* fv;
    double before[3], now[3], vel[3], h = 0.0, down = 0.0, speed = 0.0, throttle, hardest = 0.0;
    uint32_t parts;
    int i, mode = -1, burning = 0;
    fly("case", -1);
    parts = active()->part_count;
    sample(c->name, 1, 0);
    for (i = 1; i <= c->frames; ++i) {
        frames(1);
        if (i % c->every == 0) sample(c->name, 1, i);
    }
    save("falling");
    fly("falling", -1);
    sample(c->name, 2, 0);
    for (i = 1; i <= c->frames; ++i) {
        frames(1);
        if (i % c->every == 0) sample(c->name, 2, i);
    }
    command(KSPCORE_CMD_ALTIMETER_MODE, 0, 0, 0.0, 0.0, NULL);
    frames(1);
    if (kspcore_view_readouts(sim)->altimeter_mode != 2) command(KSPCORE_CMD_ALTIMETER_MODE, 0, 0, 0.0, 0.0, NULL);
    if (kspcore_view_readouts(sim)->speed_mode != KSPCORE_SPEED_SURFACE) command(KSPCORE_CMD_CYCLE_SPEED_MODE, 0, 0, 0.0, 0.0, NULL);
    CHECK(kspcore_view_readouts(sim)->speed_mode == KSPCORE_SPEED_SURFACE);
    command(KSPCORE_CMD_SAS_ENABLE, 1, 0, 0.0, 0.0, NULL);
    command(KSPCORE_CMD_ACTION_GROUP, GROUP_GEAR, 0, 0.0, 0.0, NULL);
    tap(KEY_SPACE);
    body_fixed(active()->com, before);
    for (i = 0; i < 20000; ++i) {
        frames(1);
        body_fixed(active()->com, now);
        speed = ground_speed(before, now, &down);
        for (int k = 0; k < 3; ++k) vel[k] = (now[k] - before[k]) / 0.02;
        memcpy(before, now, sizeof before);
        h = radar();
        CHECK(active()->part_count == parts);
        if (active()->situation == 1) break;
        {
            const double goal = sqrt(2.0 * 1.5 * fmax(h - 12.0, 0.0)) + 1.0;
            const int want = h > 8.0 ? SAS_RETROGRADE : SAS_STABILITY;
            fv = kspcore_view_flight(sim);
            if (want != mode && fv != NULL && (fv->sas_usable & (1u << want)) != 0) {
                command(KSPCORE_CMD_SAS_MODE, want, 0, 0.0, 0.0, NULL);
                body_fixed(active()->com, before);
                mode = want;
                continue;
            }
            if (speed > goal) burning = 1;
            throttle = burning ? 0.25 * (speed - goal) + 0.1 : 0.0;
            if (down < 0.5) throttle = 0.0;
            throttle = fmax(0.0, fmin(1.0, throttle));
        }
        command(KSPCORE_CMD_THROTTLE, 0, 0, throttle, 0.0, NULL);
        body_fixed(active()->com, before);
        if (i % 50 == 0) {
            const float* q = active()->root_rotation;
            const double nose[3] = {2.0 * (q[0] * q[1] - q[3] * q[2]), 1.0 - 2.0 * (q[0] * q[0] + q[2] * q[2]), 2.0 * (q[1] * q[2] + q[3] * q[0])};
            double nb[3], up = 0.0, along = 0.0, r = 0.0;
            int k;
            body_fixed(nose, nb);
            for (k = 0; k < 3; ++k) { up += nb[k] * now[k]; r += now[k] * now[k]; along -= nb[k] * vel[k]; }
            printf("  %5d radar %.1f speed %.2f down %.2f throttle %.2f sas %d/%d: nose off the vertical %.2f deg, off retrograde %.2f deg; speed mode %d\n", i, h, speed, down, throttle, mode, fv->sas_mode,
                   acos(up / sqrt(r)) * 57.29578, acos(along / speed) * 57.29578, kspcore_view_readouts(sim)->speed_mode);
        }
        hardest = down;
    }
    printf("%-16s touched down after %d frames at %.2f m/s (%.2f m/s down before it), radar %.2f\n", c->name, i, speed, hardest, h);
    CHECK(active()->situation == 1);
    command(KSPCORE_CMD_THROTTLE, 0, 0, 0.0, 0.0, NULL);
    /* 20 s to settle: the stability control is on, so its wheels let go of the ground anchor in every tick (Part.cs:8686) and the ship swings out on its
     * legs instead of being held in the middle of it */
    frames(1000);
    CHECK(active()->part_count == parts && active()->situation == 1);
    sample(c->name, 3, 0);
    for (i = 1; i <= 3000; ++i) {
        frames(1);
        if (i % 50 == 0) sample(c->name, 3, i);
    }
    save("landed");
    fly("landed", -1);
    sample(c->name, 4, 0);
    for (i = 1; i <= 4000; ++i) { /* 20 s to settle on its legs again, with its wheels at work as above, then 60 s */
        frames(1);
        if (i % 50 == 0) sample(c->name, 4, i);
    }
    printf("%-16s stands: situation %d parts %u of %u altitude %.3f\n", c->name, active()->situation, active()->part_count, parts, active()->altitude);
}

int main(int argc, char** argv) {
    flight_case c;
    FILE* f;
    int32_t id;
    int n = 0;
    if (argc < 8) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir craft cases dump [prefix ...]\n", argv[0]);
        return 2;
    }
    start_game(argc, argv, "moon");
    f = fopen(argv[6], "r");
    CHECK(f != NULL);
    dump = fopen(argv[7], "w");
    CHECK(dump != NULL);
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    enter_flight();
    frames(60);
    CHECK(kspcore_game_quicksave(sim) == 1);
    id = active()->id;
    while (read_case(f, &c)) {
        int k, wanted = argc <= 8;
        for (k = 8; k < argc; ++k) wanted = wanted || strncmp(c.name, argv[k], strlen(argv[k])) == 0;
        if (!wanted) continue;
        write_case_save("quicksave", id, &c, "case");
        if (strcmp(c.kind, "descent") == 0) {
            descend(&c);
        } else {
            run(&c, 1, "case");
            save("again");
            run(&c, 2, "again");
        }
        ++n;
    }
    fclose(f);
    fclose(dump);
    CHECK(n > 0);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_moon_flight: %d situations flown\n", n);
    return 0;
}
