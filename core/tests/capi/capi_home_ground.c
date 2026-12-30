/*
 * WP-UE-64: the ground, the sea and the scatter around the space center in the space center scene (kspcore_space_center_terrain).
 *   1. not asked for: nothing is listed (the default);
 *   2. asked for: the ground below the scene camera is there; every quad that a flight on the launch pad builds at the same place is the
 *      same to the last bit (KSP runs one sphere in both scenes);
 *   3. the sea lies on Kerbin's radius (synthetic ocean settings, tests/data/wpue11c); scatter as the setting says;
 *   4. after a visit to the editor all of it is listed again, without being built again; a flight and a switched-off scene list nothing of
 *      it, what was shown is reported removed;
 *   5. flights do not depend on it: the state hashes with and without it are equal;
 *   6. the times are printed (no gate: they depend on the machine).
 *
 *   capi_home_ground <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft> <extraction_root>
 */
#include <time.h>

#include "capi_followups_common.h"
#include "kspcore/kspcore_editor.h"
#include "kspcore/kspcore_space_center.h"

#define SCENE_SPACECENTER 5
#define MAX_QUADS 4096
#define VERTS 225
#define RADIUS 600000.0

typedef struct quad {
    int32_t id, level;
    double origin[3];
    float pos[3 * VERTS], normal[3 * VERTS], color[4 * VERTS];
} quad;

typedef struct sheet {
    quad* q;
    int n;
} sheet;

static sheet ground, sea, flight_ground, flight_sea;

static double now_ms(void) {
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}

static void take(sheet* s, const kspcore_terrain_quad* added, uint32_t n_added, const kspcore_terrain_removed* removed, uint32_t n_removed) {
    uint32_t i;
    int k;
    if (s->q == NULL) s->q = (quad*)malloc(MAX_QUADS * sizeof(quad));
    CHECK(s->q != NULL);
    for (i = 0; i < n_removed; ++i) {
        for (k = 0; k < s->n && s->q[k].id != removed[i].quad_id; ++k) {}
        CHECK(k < s->n && removed[i].body_id == 1);
        s->q[k] = s->q[--s->n];
    }
    for (i = 0; i < n_added; ++i) {
        const kspcore_pqs_quad* a = &added[i].quad;
        CHECK(added[i].body_id == 1 && a->vertex_count == VERTS);
        for (k = 0; k < s->n && s->q[k].id != a->id; ++k) {}
        if (k == s->n) CHECK(++s->n < MAX_QUADS);
        s->q[k].id = a->id;
        s->q[k].level = a->subdivision;
        memcpy(s->q[k].origin, a->origin, sizeof a->origin);
        memcpy(s->q[k].pos, a->positions, sizeof s->q[k].pos);
        memcpy(s->q[k].normal, a->normals, sizeof s->q[k].normal);
        if (a->colors != NULL) memcpy(s->q[k].color, a->colors, sizeof s->q[k].color);
        else memset(s->q[k].color, 0, sizeof s->q[k].color);
    }
}

static void collect_quads(sheet* land, sheet* water) {
    const kspcore_snapshot_view* s = snap();
    const kspcore_ocean_view* o = kspcore_ocean(sim);
    take(land, s->quads_added, s->quads_added_count, s->quads_removed, s->quads_removed_count);
    CHECK(o != NULL);
    take(water, o->quads_added, o->quads_added_count, o->quads_removed, o->quads_removed_count);
}

static void run(int n, sheet* land, sheet* water) {
    int i;
    for (i = 0; i < n; ++i) {
        frames(1);
        collect_quads(land, water);
    }
}

/* a scene the test asked for: the shell drops what it shows, then the scene starts; returns the milliseconds of kspcore_scene_loaded */
static double start_scene(int scene, sheet* land, sheet* water) {
    double t;
    frames(1);
    land->n = water->n = 0;
    t = now_ms();
    CHECK(kspcore_scene_loaded(sim, scene) == 1);
    t = now_ms() - t;
    collect_quads(land, water);
    return t;
}

static double to_space_center(sheet* land, sheet* water) {
    CHECK(kspcore_game_load_scene(sim, SCENE_SPACECENTER) == 1);
    return start_scene(SCENE_SPACECENTER, land, water);
}

/* the camera in Kerbin's own axes: conj(body_rotation) p body_rotation */
static void camera_at(double* out) {
    kspcore_scene_camera_info c;
    double x, y, z, w, t[3];
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    CHECK(kspcore_scene_camera_get(sim, &c) == 1 && c.valid == 1);
    x = -c.body_rotation[0], y = -c.body_rotation[1], z = -c.body_rotation[2], w = c.body_rotation[3];
    t[0] = 2.0 * (y * c.position[2] - z * c.position[1]);
    t[1] = 2.0 * (z * c.position[0] - x * c.position[2]);
    t[2] = 2.0 * (x * c.position[1] - y * c.position[0]);
    out[0] = c.position[0] + w * t[0] + y * t[2] - z * t[1];
    out[1] = c.position[1] + w * t[1] + z * t[0] - x * t[2];
    out[2] = c.position[2] + w * t[2] + x * t[1] - y * t[0];
}

static double norm3(const double* p) { return sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]); }

/* the vertex nearest to the straight line through `at`: its height over the radius, and in *away its distance from that line */
static double height_below(const sheet* s, const double* at, double* away) {
    const double r = norm3(at);
    double best = 1e300, height = 0.0;
    int i, k, j;
    for (i = 0; i < s->n; ++i)
        for (k = 0; k < VERTS; ++k) {
            double p[3], along = 0.0, off = 0.0;
            for (j = 0; j < 3; ++j) p[j] = s->q[i].origin[j] + s->q[i].pos[3 * k + j], along += p[j] * at[j] / r;
            for (j = 0; j < 3; ++j) off += (p[j] - along * at[j] / r) * (p[j] - along * at[j] / r);
            if (along > 0.0 && off < best) best = off, height = norm3(p) - RADIUS;
        }
    *away = sqrt(best);
    return height;
}

/* quads of `a` that `b` has at the same place (a quad's origin is its centre: no other level has one there): all the same? */
static int same_quads(const sheet* a, const sheet* b, int* levels) {
    int i, k, n = 0;
    for (i = 0; i < a->n; ++i)
        for (k = 0; k < b->n; ++k) {
            if (a->q[i].level != b->q[k].level || memcmp(a->q[i].origin, b->q[k].origin, sizeof a->q[i].origin) != 0) continue;
            CHECK(memcmp(a->q[i].pos, b->q[k].pos, sizeof a->q[i].pos) == 0);
            CHECK(memcmp(a->q[i].color, b->q[k].color, sizeof a->q[i].color) == 0);
            if (levels != NULL && a->q[i].level > *levels) *levels = a->q[i].level;
            ++n;
        }
    return n;
}

static void launch_saved(void) {
    CHECK(kspcore_game_fly_vessel(sim, save_folder, "quicksave", -1) == 1);
    start_scene(KSPCORE_SCENE_FLIGHT, &flight_ground, &flight_sea);
}

int main(int argc, char** argv) {
    double at[3], away, height, first, again, plain, t;
    uint64_t without, with;
    const kspcore_ocean_view* o;
    int i, k, same, level = 0, n_land, n_sea;

    CHECK(argc > 6);
    extraction_root = argv[6];
    start_game(argc, argv, "home_ground");
    CHECK(kspcore_settings_set("PLANET_SCATTER", "True") == 1);
    CHECK(kspcore_space_center_terrain(NULL, 1) == 0);

    /* ---- not asked for ---- */
    CHECK(kspcore_scene_camera_enable(sim, 1) == 1);
    to_space_center(&ground, &sea); /* the first one also reads the bodies' height maps */
    plain = to_space_center(&ground, &sea);
    run(5, &ground, &sea);
    CHECK(ground.n == 0 && sea.n == 0 && kspcore_ocean(sim)->present == 0 && kspcore_scatter(sim)->present == 0);

    /* ---- a flight without it, twice ---- */
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    start_scene(KSPCORE_SCENE_FLIGHT, &flight_ground, &flight_sea);
    run(60, &flight_ground, &flight_sea);
    CHECK(kspcore_game_quicksave(sim) == 1);
    to_space_center(&ground, &sea);
    run(20, &ground, &sea);
    launch_saved();
    run(200, &flight_ground, &flight_sea);
    to_space_center(&ground, &sea);
    run(20, &ground, &sea);
    launch_saved();
    run(200, &flight_ground, &flight_sea);
    without = kspcore_snapshot_hash(snap());

    /* ---- asked for ---- */
    CHECK(kspcore_space_center_terrain(sim, 1) == 1);
    first = to_space_center(&ground, &sea);
    n_land = ground.n;
    run(20, &ground, &sea);
    CHECK(n_land > 20 && ground.n > 50);
    CHECK(kspcore_scatter(sim)->present == 1 && kspcore_scatter(sim)->body_id == 1);
    camera_at(at);
    height = height_below(&ground, at, &away);
    printf("the camera is %.1f m over the radius, the ground below it %.1f m (a vertex %.1f m away)\n", norm3(at) - RADIUS, height, away);
    CHECK(away < 200.0);
    CHECK(height > 60.0 && height < 70.0); /* the KSC's plain: PQSMod_FlattenArea "KSC" flattenTo 64.8 m around it */
    CHECK(norm3(at) - RADIUS > height);
    o = kspcore_ocean(sim);
    CHECK(o->present == 1 && o->body_id == 1 && o->radius == RADIUS && sea.n > 20);
    for (i = 0; i < sea.n; ++i)
        for (k = 0; k < VERTS; ++k) {
            const double p[3] = {sea.q[i].origin[0] + sea.q[i].pos[3 * k], sea.q[i].origin[1] + sea.q[i].pos[3 * k + 1],
                                 sea.q[i].origin[2] + sea.q[i].pos[3 * k + 2]};
            CHECK(fabs(norm3(p) - RADIUS) < 0.05);
        }
    same = same_quads(&ground, &flight_ground, &level);
    printf("%d ground and %d sea quads; %d of the ground are in the flight on the pad too (%d there), the same to the bit; finest level %d\n",
           ground.n, sea.n, same, flight_ground.n, level);
    CHECK(same > ground.n / 2); /* the flight's sphere stands around the pad, this one around the camera */
    for (i = 0; i < flight_ground.n; ++i) CHECK(flight_ground.q[i].level <= level);

    /* ---- the editor and back ---- */
    n_land = ground.n;
    n_sea = sea.n;
    CHECK(kspcore_editor_open(sim, KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_CLEAN, NULL) == 1);
    start_scene(KSPCORE_SCENE_EDITOR, &ground, &sea);
    run(5, &ground, &sea);
    CHECK(ground.n == 0 && sea.n == 0 && kspcore_ocean(sim)->present == 0 && kspcore_scatter(sim)->present == 0);
    CHECK(kspcore_editor_exit(sim, 1) == 1);
    again = start_scene(SCENE_SPACECENTER, &ground, &sea);
    CHECK(ground.n > 50); /* at once */
    run(20, &ground, &sea);
    CHECK(ground.n == n_land && sea.n == n_sea);
    t = now_ms();
    run(100, &ground, &sea);
    printf("starting the scene: %.0f ms without, %.0f ms the first time, %.0f ms after the editor; %.2f ms a frame\n", plain, first, again, (now_ms() - t) / 100.0);

    /* ---- the same flight after it ---- */
    launch_saved();
    run(200, &flight_ground, &flight_sea);
    with = kspcore_snapshot_hash(snap());
    printf("state hash after the flight: %016llx without, %016llx with the space center's ground\n", (unsigned long long)without, (unsigned long long)with);
    CHECK(with == without);

    /* ---- switched off and on in the scene ---- */
    to_space_center(&ground, &sea);
    run(20, &ground, &sea);
    CHECK(ground.n == n_land);
    CHECK(kspcore_space_center_terrain(sim, 0) == 1);
    run(1, &ground, &sea);
    CHECK(ground.n == 0 && sea.n == 0 && kspcore_scatter(sim)->present == 0);
    CHECK(kspcore_space_center_terrain(sim, 1) == 1);
    run(20, &ground, &sea);
    CHECK(ground.n == n_land && sea.n == n_sea);

    kspcore_sim_destroy(sim); /* with it shown */
    kspcore_game_shutdown();
    printf("capi_home_ground: ok\n");
    return 0;
}
