/*
 * WP-57a ctest capi.tutorial_*: the stock trainings played to their last page in the hosted game by a scripted player, through the C ABI
 * only. The player reads the tutorial window, the snapshot and the HUD view-models, and does what the page asks: it presses the window's
 * button (KSPCORE_CMD_TUTORIAL_PRESS) and flies with keys in the input frame and with the commands of kspcore_frame.h. No condition is
 * forced.
 *
 * argv: 1 game_root  2 data_dir  3 reduced_model_dir  4 saves_dir  5 mode: list | basics | suborbital | ascent | orbit101  [6: -v]
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "capi_autosave_off.h"
#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_tutorial.h"

#define KEY_SPACE 32
#define KEY_A 97
#define KEY_D 100
#define KEY_M 109
#define KEY_S 115
#define KEY_T 116
#define KEY_W 119
#define KEY_X 120
#define KEY_Z 122
#define KEY_LSHIFT 304
#define KEY_LCTRL 306
#define DT 0.02

static int failures = 0;
static int log_lines = 0;
static int verbose = 0;

static void on_log(int level, const char* message, void* user) {
    (void)user;
    if ((level >= KSPCORE_LOG_ERROR || strstr(message, "Exception")) && log_lines < 40) {
        ++log_lines;
        printf("[log %d] %s\n", level, message);
    }
}

#define CHECK(cond)                                                   \
    do {                                                              \
        if (!(cond)) {                                                \
            printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                               \
        }                                                             \
    } while (0)

/* ---- the scripted player ------------------------------------------------------------------------------------------------- */

#define PRESS_AFTER 30   /* frames a page is read before anything is done on it */
#define SETTLE 100       /* frames after the scene has loaded */

typedef struct player {
    kspcore_sim* sim;
    int frame, page_frames;
    char page[64];
    int down[16], held[16], up[16];
    int n_down, n_held, n_up;
    int release[16], n_release;
    int pitch_key, yaw_key, throttle_key;
    double prev_x, prev_y;
    kspcore_command cmds[8];
    int n_cmds;
    /* what the player sees */
    kspcore_tutorial_state tut;
    kspcore_tutorial_window win;
    const kspcore_vessel_state* vessel;
    const kspcore_navball_view* navball;
    const kspcore_flight_view* flight;
    const kspcore_staging_view* staging;
    double body_radius, ap_alt, pe_alt, ut;
    int warp_index;
    double node_in, node_dv;
    int nodes;
    char pages[4096]; /* the pages shown, in order */
    int last_stage_press;
} player;

static void tap(player* p, int key) {
    p->down[p->n_down++] = key;
    p->held[p->n_held++] = key;
    p->release[p->n_release++] = key;
}

/* holds `want` (0 none) in place of *was */
static void hold(player* p, int* was, int want) {
    if (*was && *was != want) p->up[p->n_up++] = *was;
    if (want) {
        if (*was != want) p->down[p->n_down++] = want;
        p->held[p->n_held++] = want;
    }
    *was = want;
}

static void command(player* p, int kind, int i0, int i1, double d0) {
    kspcore_command* c = &p->cmds[p->n_cmds++];
    memset(c, 0, sizeof *c);
    c->struct_size = sizeof *c;
    c->kind = kind;
    c->i0 = i0;
    c->i1 = i1;
    c->d0 = d0;
}

static double length3(const double v[3]) { return sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

/* steers the nose to the navball marker (or burn vector) at (x, y, z) in the ball's frame: x right, y up, z towards the pilot.
 * Returns the angle left, radians. */
static double steer(player* p, const float v[3]) {
    const double len = sqrt((double)v[0] * v[0] + (double)v[1] * v[1] + (double)v[2] * v[2]);
    double x, y, z, dx, dy, ax, ay;
    const double dead = 0.01, lead = 1.0;
    if (len <= 0.0) return 3.14;
    x = v[0] / len;
    y = v[1] / len;
    z = v[2] / len;
    dx = (x - p->prev_x) / DT;
    dy = (y - p->prev_y) / DT;
    p->prev_x = x;
    p->prev_y = y;
    ax = x + lead * dx;
    ay = y + lead * dy;
    if (z < 0.0 && fabs(x) < 0.2 && fabs(y) < 0.2) ay = 1.0; /* dead astern: go over the top */
    hold(p, &p->yaw_key, ax > dead ? KEY_D : ax < -dead ? KEY_A : 0);
    hold(p, &p->pitch_key, ay > dead ? KEY_S : ay < -dead ? KEY_W : 0);
    return atan2(sqrt(x * x + y * y), z);
}

static void let_go(player* p) {
    hold(p, &p->yaw_key, 0);
    hold(p, &p->pitch_key, 0);
}

/* the throttle keys until the gauge reads `want` */
static void throttle_to(player* p, double want) {
    const double now = p->flight && p->flight->valid ? p->flight->throttle : 0.0;
    if (want >= 1.0) {
        hold(p, &p->throttle_key, 0);
        if (now < 0.999) tap(p, KEY_Z);
    } else if (want <= 0.0) {
        hold(p, &p->throttle_key, 0);
        if (now > 0.001) tap(p, KEY_X);
    } else {
        hold(p, &p->throttle_key, now < want - 0.01 ? KEY_LSHIFT : now > want + 0.01 ? KEY_LCTRL : 0);
    }
}

static void sas(player* p, int on) {
    if (p->flight && p->flight->valid && (p->flight->sas_enabled != 0) != (on != 0) && p->page_frames % 10 == 0) tap(p, KEY_T);
}

static void stage(player* p) {
    if (p->frame - p->last_stage_press < 100) return;
    p->last_stage_press = p->frame;
    tap(p, KEY_SPACE);
}

static int enabled_button(const player* p) {
    int i, found = -1;
    if (!p->win.shown) return -1;
    for (i = 0; i < (int)p->win.item_count; ++i)
        if (p->win.items[i].kind == KSPCORE_TUTORIAL_ITEM_BUTTON && p->win.items[i].enabled) found = i; /* "next" is the last */
    return found;
}

static void press_next(player* p) {
    const int i = enabled_button(p);
    if (i >= 0 && p->page_frames >= PRESS_AFTER && p->page_frames % PRESS_AFTER == 0) command(p, KSPCORE_CMD_TUTORIAL_PRESS, i, (int)p->win.serial, 0.0);
}

static int is(const player* p, const char* page) { return strcmp(p->page, page) == 0; }

static int observe(player* p) {
    const kspcore_snapshot_view* s = kspcore_snapshot(p->sim);
    const kspcore_orbit_view* orbits = NULL;
    const kspcore_maneuver_view* nodes = NULL;
    uint32_t i, n;
    p->vessel = NULL;
    p->body_radius = 600000.0;
    if (!s) return 0;
    p->ut = s->frame.ut;
    p->warp_index = s->frame.warp_index;
    for (i = 0; i < s->vessel_count; ++i)
        if (s->vessels[i].flags & KSPCORE_VESSEL_ACTIVE) p->vessel = &s->vessels[i];
    for (i = 0; i < s->body_count; ++i)
        if (s->bodies[i].id == s->frame.dominant_body_id) p->body_radius = s->bodies[i].radius;
    p->navball = kspcore_view_navball(p->sim);
    p->flight = kspcore_view_flight(p->sim);
    p->staging = kspcore_view_staging(p->sim);
    p->ap_alt = p->pe_alt = 0.0;
    n = kspcore_view_orbits(p->sim, &orbits);
    if (n > 0) {
        p->ap_alt = length3(orbits[0].ap) - p->body_radius;
        p->pe_alt = length3(orbits[0].pe) - p->body_radius;
    }
    n = kspcore_view_maneuvers(p->sim, &nodes);
    p->nodes = (int)n;
    p->node_in = n ? nodes[0].time_to : 0.0;
    p->node_dv = n ? nodes[0].burn_dv : 0.0;
    memset(&p->tut, 0, sizeof p->tut);
    memset(&p->win, 0, sizeof p->win);
    if (!kspcore_tutorial_get_state(p->sim, &p->tut)) return 0;
    kspcore_tutorial_get_window(p->sim, &p->win);
    return 1;
}

typedef void (*pilot_fn)(player*);

/* One game frame: the input, the frame, what is seen, then what the pilot does about it. */
static int step(player* p, pilot_fn pilot) {
    kspcore_input_frame in;
    int32_t down[16], held[16], up[16];
    int i;
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.screen_width = 1280;
    in.screen_height = 720;
    in.has_focus = 1;
    in.real_time_since_startup = (float)p->frame * 0.02f;
    for (i = 0; i < p->n_down; ++i) down[i] = p->down[i];
    for (i = 0; i < p->n_held; ++i) held[i] = p->held[i];
    for (i = 0; i < p->n_up; ++i) up[i] = p->up[i];
    in.keys_down = down;
    in.keys_down_count = (uint32_t)p->n_down;
    in.keys_held = held;
    in.keys_held_count = (uint32_t)p->n_held;
    in.keys_up = up;
    in.keys_up_count = (uint32_t)p->n_up;
    if (p->n_cmds) kspcore_commands_submit(p->sim, p->cmds, (size_t)p->n_cmds);
    p->n_cmds = p->n_down = p->n_held = p->n_up = 0;
    if (kspcore_input_set_frame(p->sim, &in) != 1 || !kspcore_frame(p->sim, DT)) {
        printf("frame %d: %s\n", p->frame, kspcore_last_error());
        return 0;
    }
    ++p->frame;
    for (i = 0; i < p->n_release; ++i) p->up[p->n_up++] = p->release[i];
    p->n_release = 0;
    if (p->frame < SETTLE || !observe(p)) return 1;
    if (p->tut.active && strcmp(p->page, p->tut.page) != 0) {
        snprintf(p->page, sizeof p->page, "%s", p->tut.page);
        p->page_frames = 0;
        printf("frame %6d  %-22s alt %7.0f  ap %8.0f  pe %9.0f  stage %d  \"%s\"\n", p->frame, p->page,
               p->vessel ? p->vessel->altitude : 0.0, p->ap_alt, p->pe_alt, p->staging && p->staging->valid ? p->staging->current_stage : -1,
               p->win.shown ? p->win.title : "");
        if (strlen(p->pages) + strlen(p->page) + 2 < sizeof p->pages) {
            strcat(p->pages, p->page);
            strcat(p->pages, "|");
        }
    } else {
        ++p->page_frames;
    }
    if (verbose && p->frame % 250 == 0)
        printf("    frame %d %s alt %.0f ap %.0f pe %.0f thr %.2f srf %.0f vs %.1f nodes %d in %.1f dv %.1f\n", p->frame, p->page,
               p->vessel ? p->vessel->altitude : 0.0, p->ap_alt, p->pe_alt, p->flight ? p->flight->throttle : 0.0f,
               p->vessel ? (double)p->vessel->surface_speed : 0.0, p->vessel ? (double)p->vessel->vertical_speed : 0.0, p->nodes, p->node_in, p->node_dv);
    if (getenv("TUT_EXP") && p->vessel && p->frame % 25 == 0) {
        static float q0[4];
        const float* q = p->vessel->root_rotation;
        double d = fabs((double)q[0]*q0[0]+q[1]*q0[1]+q[2]*q0[2]+q[3]*q0[3]);
        printf("      exp %d %s rate %.3f thr %.2f mode %d dv %.0f in %.1f pe %.0f srf %.0f alt %.0f\n", p->frame, p->page, 2*acos(fmin(1.0,d))/(25*DT), p->flight ? p->flight->throttle : 0.0f, p->flight ? p->flight->sas_mode : 0, p->node_dv, p->node_in, p->pe_alt, p->vessel->surface_speed, p->vessel->altitude);
        memcpy(q0, q, sizeof q0);
    }
    if (getenv("TUT_EXP") && p->vessel && p->frame % 25 == 0) {
        static float q0[4];
        const float* q = p->vessel->root_rotation;
        double d = fabs((double)q[0]*q0[0]+q[1]*q0[1]+q[2]*q0[2]+q[3]*q0[3]);
        printf("      exp %d %s rate %.3f thr %.2f sas %d mode %d dv %.0f in %.1f pe %.0f\n", p->frame, p->page, 2*acos(fmin(1.0,d))/(25*DT), p->flight ? p->flight->throttle : 0.0f, p->flight ? p->flight->sas_enabled : 0, p->flight ? p->flight->sas_mode : 0, p->node_dv, p->node_in, p->pe_alt);
        memcpy(q0, q, sizeof q0);
    }
    if (p->tut.active) pilot(p);
    return 1;
}

/* Plays the training until `until` is the page or the window has closed for good. */
static void play(kspcore_sim* sim, const char* name, pilot_fn pilot, int max_frames, const char* expected) {
    static player p;
    kspcore_training t;
    int i, n, found = 0;
    memset(&p, 0, sizeof p);
    p.sim = sim;
    p.last_stage_press = -1000;
    n = kspcore_training_count(sim, KSPCORE_TRAINING_TUTORIALS);
    for (i = 0; i < n; ++i)
        if (kspcore_training_get(sim, KSPCORE_TRAINING_TUTORIALS, i, &t) == 1 && strcmp(t.name, name) == 0) found = 1;
    CHECK(found);
    if (!kspcore_training_start(sim, KSPCORE_TRAINING_TUTORIALS, name, 1)) {
        printf("start failed: %s\n", kspcore_last_error());
        ++failures;
        return;
    }
    CHECK(kspcore_frame(sim, DT) == 1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) == 1);
    CHECK(autosave_off(sim));
    for (i = 0; i < max_frames; ++i) {
        if (!step(&p, pilot)) {
            ++failures;
            break;
        }
        if (p.frame > SETTLE + 10 && !p.tut.active) break; /* CompleteTutorial / CloseTutorialWindow */
    }
    printf("%s: %d frames, completed %d\n", name, p.frame, p.tut.completed);
    printf("pages: %s\n", p.pages);
    CHECK(p.tut.completed == 1);
    CHECK(strcmp(p.pages, expected) == 0);
}

/* TutorialFlightBasics: read the briefings, launch, deploy the parachute, land. */
static void pilot_basics(player* p) {
    if (is(p, "readyToLaunch") || is(p, "readyChute")) {
        if (p->page_frames >= PRESS_AFTER) stage(p);
    } else {
        press_next(p);
    }
}

static int marker(const player* p, int which, float out[3]) {
    if (!p->navball || !p->navball->valid) return 0;
    out[0] = p->navball->markers[which].local_position[0];
    out[1] = p->navball->markers[which].local_position[1];
    out[2] = p->navball->markers[which].local_position[2];
    return out[0] != 0.0f || out[1] != 0.0f || out[2] != 0.0f;
}

static double fly_to(player* p, int which) {
    float v[3];
    if (!marker(p, which, v)) {
        let_go(p);
        return 3.14;
    }
    return steer(p, v);
}

static int in_map(const player* p) {
    const kspcore_patch_view* patches = NULL;
    return kspcore_view_patches(p->sim, &patches) > 0;
}

static void map_view(player* p, int on) {
    if (in_map(p) != on && p->page_frames >= PRESS_AFTER && p->page_frames % PRESS_AFTER == 0) tap(p, KEY_M);
}

/* TutorialFlightSuborbital: throttle and SAS as asked, the pitch programme after the navball's target marker, the capsule home. */
static void pilot_suborbital(player* p) {
    if (is(p, "prepForLaunch")) {
        throttle_to(p, 0.68);
        sas(p, 1);
        press_next(p);
    } else if (is(p, "readyToLaunch")) {
        if (p->page_frames >= PRESS_AFTER) stage(p);
    } else if (is(p, "pitchProgramWait")) {
        ;
    } else if (is(p, "pitchProgram1") || is(p, "holdMid") || is(p, "pitchProgram2") || is(p, "holdSteady")) {
        fly_to(p, KSPCORE_MARKER_TARGET);
        if (is(p, "holdSteady")) throttle_to(p, 1.0);
    } else if (is(p, "holdSteady2")) {
        let_go(p);
    } else if (is(p, "reorient") || is(p, "stabilize")) {
        throttle_to(p, 0.0);
        sas(p, 1);
        fly_to(p, KSPCORE_MARKER_TARGET);
    } else if (is(p, "decouple") || is(p, "reentry")) {
        let_go(p);
        if (p->page_frames >= PRESS_AFTER) stage(p);
    } else if (is(p, "sasOff")) {
        let_go(p);
        sas(p, 0);
    } else {
        let_go(p);
        press_next(p);
    }
}

/* "Lock Gimbal" in the part window of the engine */
static void lock_gimbal(player* p, const char* engine) {
    const kspcore_snapshot_view* s = kspcore_snapshot(p->sim);
    kspcore_part_window_item items[64];
    uint32_t i;
    size_t n, k;
    for (i = 0; i < s->part_count; ++i) {
        const char* name = kspcore_game_model_name(s->parts[i].model_id);
        if (!name || strcmp(name, engine) != 0 || !p->vessel || s->parts[i].vessel_id != p->vessel->id) continue;
        n = kspcore_part_window(p->sim, s->parts[i].id, items, 64);
        for (k = 0; k < n && k < 64; ++k)
            if (strcmp(items[k].name, "gimbalLock") == 0 && p->n_cmds < 8) {
                command(p, KSPCORE_CMD_PART_FIELD, (int)s->parts[i].id, items[k].module_index, 1.0);
                p->cmds[p->n_cmds - 1].text = "gimbalLock";
            }
    }
}

/* TutorialAscent: the gravity turn after the target marker, the two stages, the circularisation after the maneuver node. */
static void pilot_ascent(player* p) {
    if (is(p, "flightPlan")) {
        throttle_to(p, 1.0);
        press_next(p);
    } else if (is(p, "readyToLaunch")) {
        if (p->page_frames >= PRESS_AFTER) stage(p);
    } else if (is(p, "liftoff") || is(p, "turnStart") || is(p, "solidsNear") || is(p, "solidsGone")) {
        fly_to(p, KSPCORE_MARKER_TARGET);
    } else if (is(p, "solidsDone") || is(p, "lowerNear") || is(p, "lowerGone")) {
        fly_to(p, KSPCORE_MARKER_TARGET);
        if (p->page_frames >= PRESS_AFTER) stage(p);
    } else if (is(p, "upperLit") || is(p, "openNavball")) {
        fly_to(p, KSPCORE_MARKER_TARGET);
    } else if (is(p, "seco")) {
        if (in_map(p)) {
            map_view(p, 0);
        } else {
            if (p->ap_alt > 80200.0) throttle_to(p, 0.0);
            fly_to(p, KSPCORE_MARKER_TARGET);
        }
    } else if (is(p, "coast")) {
        let_go(p);
        throttle_to(p, 0.0);
    } else if (is(p, "outOfAtmo") || is(p, "nearAp") || is(p, "circularize")) {
        const kspcore_burn_view* b = kspcore_view_burn(p->sim);
        let_go(p);
        sas(p, 1);
        if (p->page_frames == PRESS_AFTER) lock_gimbal(p, "liquidEngine3.v2");
        if (is(p, "outOfAtmo")) press_next(p);
        if (p->nodes && p->navball && p->flight && p->flight->valid) {
            const float* v = p->navball->maneuver_vector;
            const double len = sqrt((double)v[0] * v[0] + (double)v[1] * v[1] + (double)v[2] * v[2]);
            const double angle = len > 0.0 ? acos(fmax(-1.0, fmin(1.0, v[2] / len))) : 3.14;
            const double half = b && b->valid && b->shown ? 0.5 * b->estimated_burn_time : 10.0;
            const int burning = p->flight->throttle > 0.0f;
            /* the SAS button for the maneuver node turns the ship */
            const int mode = (p->flight->sas_usable & (1u << 9)) ? 9 : 1;
            if (p->flight->sas_mode != mode && p->page_frames % 10 == 0) command(p, KSPCORE_CMD_SAS_MODE, mode, 0, 0.0);
            /* a gentle burn: at full thrust this light stage turns faster than its wheel can hold it */
            if (p->node_in <= 5.0 * half + 0.5 && angle < (burning ? 0.8 : 0.15))
                throttle_to(p, p->node_dv > 15.0 ? 1.0 : p->node_dv > 1.0 ? 0.08 : 0.0);
            else
                throttle_to(p, 0.0);
            if (is(p, "circularize")) press_next(p);
        }
    } else {
        let_go(p);
        press_next(p);
    }
}

/* full thrust once the nose is on the marker */
static void burn_at(player* p, int which) {
    const double angle = fly_to(p, which);
    throttle_to(p, angle < 0.08 ? 1.0 : angle > 0.3 ? 0.0 : (p->flight && p->flight->valid ? p->flight->throttle : 0.0));
}

static void warp_once(player* p, int index) {
    if (p->page_frames == PRESS_AFTER) command(p, KSPCORE_CMD_TIME_WARP_INDEX, index, 0, 0.0);
}

/* TutorialOrbit101: raise the apoapsis, then the periapsis, change the inclination, come down again. */
static void pilot_orbit101(player* p) {
    if (is(p, "whatsAnOrbit") || is(p, "waitForMap1")) {
        map_view(p, 1);
    } else if (is(p, "mapView")) {
        map_view(p, 0);
    } else if (is(p, "raiseAp1") || is(p, "waitForPeriapsis1")) {
        warp_once(p, 3);
    } else if (is(p, "raiseAp2")) {
        if (!p->tut.navball_maneuver && p->page_frames >= PRESS_AFTER && p->page_frames % PRESS_AFTER == 0)
            command(p, KSPCORE_CMD_TUTORIAL_NAVBALL, 0, 0, 0.0);
    } else if (is(p, "raiseAp3a")) {
        sas(p, 1);
        fly_to(p, KSPCORE_MARKER_PROGRADE);
    } else if (is(p, "raiseAp3b") || is(p, "raiseAp4") || is(p, "raisePe1") || is(p, "raisePe2")) {
        burn_at(p, KSPCORE_MARKER_PROGRADE);
    } else if (is(p, "raiseAp5") || is(p, "raiseAp6") || is(p, "raisePe3") || is(p, "incChange3") || is(p, "lowerPe3")) {
        let_go(p);
        throttle_to(p, 0.0);
        press_next(p);
    } else if (is(p, "waitForApoapsis1")) {
        fly_to(p, KSPCORE_MARKER_PROGRADE);
        warp_once(p, 3);
    } else if (is(p, "NormalVectors") || is(p, "incChange2")) {
        burn_at(p, KSPCORE_MARKER_NORMAL);
    } else if (is(p, "lowerPe1") || is(p, "lowerPe2")) {
        burn_at(p, KSPCORE_MARKER_RETROGRADE);
    } else {
        press_next(p);
    }
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    kspcore_sim* sim;
    const char* mode;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 6) {
        printf("usage: capi_tutorial game_root data_dir reduced_model_dir saves_dir mode [-v]\n");
        return 2;
    }
    mode = argv[5];
    verbose = argc > 6;
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.guid_seed = 4242u;
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = argv[4];
    CHECK(kspcore_game_init(&cfg) == 1);
    CHECK(kspcore_game_load_database(NULL, NULL) == 1);
    kspcore_set_log_callback(on_log, NULL);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    if (!sim) return 1;

    if (strcmp(mode, "list") == 0) {
        int set, i;
        for (set = 0; set < 2; ++set) {
            const int n = kspcore_training_count(sim, set);
            if (n < 0) printf("%s\n", kspcore_last_error());
            CHECK(n > 0);
            printf("set %d: %d entries\n", set, n);
            for (i = 0; i < n; ++i) {
                kspcore_training t;
                CHECK(kspcore_training_get(sim, set, i, &t) == 1);
                printf("  %-28s %-30s lesson=%-26s supported=%d compatible=%d resumable=%d banner=%s\n", t.name, t.title, t.lesson, t.supported,
                       t.compatible, t.resumable, t.banner);
                CHECK(t.compatible == 1);
                CHECK(t.title[0] != '\0' && t.title[0] != '#');
                CHECK(t.description[0] != '\0' && t.description[0] != '#');
                CHECK(t.banner[0] != '\0');
                CHECK(t.resumable == 0);
            }
            CHECK(n == (set == KSPCORE_TRAINING_SCENARIOS ? 2 : 14));
        }
    } else if (strcmp(mode, "basics") == 0) {
        play(sim, "B_flightBasics", pilot_basics, 40000,
             "welcome|basic controls|yprdiag|PYRsummary|basicControlsSummary|staging|navball|altimeter|chuteColors|readyToLaunch|shipLaunched|"
             "readyChute|waitToSlow|coastDown|landed|");
    } else if (strcmp(mode, "suborbital") == 0) {
        play(sim, "B_fsuborbital", pilot_suborbital, 80000,
             "welcome|flightPlan|throttle|SAS|prepForLaunch|readingwarning|readyToLaunch|pitchProgramWait|pitchProgram1|holdMid|pitchProgram2|"
             "holdSteady|holdSteady2|burnout|coast|science|reorient|stabilize|decouple|sasOff|reentry|chuteWait|chuteDeployed|splashdown|");
    } else if (strcmp(mode, "ascent") == 0) {
        play(sim, "B_goForOrbit", pilot_ascent, 80000,
             "welcome|flightPlan|readyToLaunch|liftoff|turnStart|solidsNear|solidsDone|solidsGone|lowerNear|lowerGone|upperLit|openNavball|seco|"
             "coast|outOfAtmo|nearAp|circularize|inOrbit|summary|");
    } else if (strcmp(mode, "orbit101") == 0) {
        play(sim, "C_Orbit101", pilot_orbit101, 300000,
             "welcome|whatsAnOrbit|mapView|attitude1|attitude2|attitude3|navball|waitForMap1|raiseAp1|waitForPeriapsis1|raiseAp2|raiseAp3a|raiseAp3b|"
             "raiseAp4|raiseAp5|raiseAp6|waitForApoapsis1|raisePe1|raisePe2|raisePe3|incChange1|NormalVectors|incChange2|incChange3|lowerPe1|lowerPe2|"
             "lowerPe3|conclusion|");
    } else {
        printf("unknown mode %s\n", mode);
        ++failures;
    }

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("%s (%d failures)\n", failures ? "FAILED" : "OK", failures);
    return failures ? 1 : 0;
}
