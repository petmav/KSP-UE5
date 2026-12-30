/*
 * WP-UE-11d: the terrain scatter through the C ABI (kspcore_scatter), on Kerbal 1.
 *   1. KSP's default (GameSettings.PLANET_SCATTER False): nothing is listed;
 *   2. switched on: the vessel stands on Kerbin's plain at 15 S 100 E (the second scene of tools/wp12d); every scatter quad lies on a ground
 *      quad of the snapshot, with its origin, and every instance on an edge or a diagonal between two neighbouring vertices of it, its
 *      vertical offset taken off;
 *   3. the setting is changed during the flight: nothing happens until the next flight scene, where it counts; the old ids are removed;
 *   4. a hop over the plain: quads come during the flight; ids never name two placements (quads that go while the sphere's target moves
 *      on: doctest WP-UE-11d);
 *   5. a landing on the Mun: the scene starts with Kerbin's ground, the body changes, the new one's rocks are there;
 *   6. the flights do not depend on it: their snapshot hashes with and without scatter are equal (each flight follows one of the same
 *      kind: a scene keeps traces of the one before it in the last digits, with or without scatter);
 *   7. the frame times with and without it are printed (no gate: they depend on the machine).
 *
 *   capi_scatter <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft>
 */
#include <time.h>

#include "capi_followups_common.h"
#include "capi_craft.h"

#define MAX_SHOWN 4096
#define MAX_GROUND 8192
#define MAX_IDS 65536
#define MAX_VERTS 400

typedef struct ground_quad {
    int id, count, rank;
    double origin[3];
    float pos[3 * MAX_VERTS];
} ground_quad;

typedef struct shown_quad {
    uint32_t id, count;
    int32_t kind, body, quad;
} shown_quad;

static ground_quad ground[MAX_GROUND];
static int n_ground;
static shown_quad shown[MAX_SHOWN];
static int n_shown, n_standing, n_added, n_removed, n_again, n_checked, max_shown;
static double id_sum[MAX_IDS]; /* 0: never listed */
static double worst_off_ground;
static double frame_ms, worst_frame_ms, top;
static int n_timed;

static double now_ms(void) {
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}

static ground_quad* find_ground(int id) {
    int i;
    for (i = 0; i < n_ground; ++i)
        if (ground[i].id == id) return &ground[i];
    return NULL;
}

static void take_ground(const kspcore_snapshot_view* s) {
    uint32_t i;
    for (i = 0; i < s->quads_removed_count; ++i) {
        ground_quad* g = find_ground(s->quads_removed[i].quad_id);
        if (g != NULL) *g = ground[--n_ground];
    }
    for (i = 0; i < s->quads_added_count; ++i) {
        const kspcore_pqs_quad* q = &s->quads_added[i].quad;
        ground_quad* g = find_ground(q->id);
        if (g == NULL) {
            CHECK(n_ground < MAX_GROUND);
            g = &ground[n_ground++];
        }
        CHECK(q->vertex_count <= MAX_VERTS);
        g->id = q->id;
        g->count = q->vertex_count;
        g->rank = (int)(sqrt((double)q->vertex_count) + 0.5);
        memcpy(g->origin, q->origin, sizeof g->origin);
        memcpy(g->pos, q->positions, sizeof(float) * 3 * (size_t)q->vertex_count);
    }
}

static double off_segment(const double* p, const float* a, const float* b) {
    double ab[3], ap[3], len = 0.0, t = 0.0, d = 0.0;
    int k;
    for (k = 0; k < 3; ++k) {
        ab[k] = (double)b[k] - a[k];
        ap[k] = p[k] - a[k];
        len += ab[k] * ab[k];
        t += ab[k] * ap[k];
    }
    t = len > 0.0 ? t / len : 0.0;
    t = t < 0.0 ? 0.0 : t > 1.0 ? 1.0 : t;
    for (k = 0; k < 3; ++k) d += (ap[k] - t * ab[k]) * (ap[k] - t * ab[k]);
    return sqrt(d);
}

/* PQSLandControl.cs:455-470: an instance is a random point between a vertex of the ground quad and one of its lower neighbours, moved along
 * the local up by the kind's vertical offset */
static double off_ground(const ground_quad* g, const kspcore_scatter_instance* in, float offset) {
    double p[3], up[3], r = 0.0, best = 1e300;
    int i, j, k;
    for (k = 0; k < 3; ++k) {
        up[k] = g->origin[k] + in->position[k];
        r += up[k] * up[k];
    }
    r = sqrt(r);
    for (k = 0; k < 3; ++k) p[k] = in->position[k] - up[k] / r * offset;
    for (i = 1; i < g->rank; ++i)
        for (j = 1; j < g->rank; ++j) {
            const float* a = g->pos + 3 * (i * g->rank + j);
            const float* near_by[3];
            near_by[0] = a - 3;
            near_by[1] = a - 3 * g->rank;
            near_by[2] = a - 3 * g->rank - 3;
            for (k = 0; k < 3; ++k) {
                const double d = off_segment(p, a, near_by[k]);
                if (d < best) best = d;
            }
        }
    return best;
}

static void take_scatter(void) {
    const kspcore_scatter_view* v = kspcore_scatter(sim);
    uint32_t i, n;
    int k;
    CHECK(v != NULL && v->struct_size == sizeof *v);
    for (i = 0; i < v->quads_removed_count; ++i) {
        const kspcore_scatter_removed* r = &v->quads_removed[i];
        for (k = 0; k < n_shown && shown[k].id != r->id; ++k) {}
        CHECK(k < n_shown && shown[k].kind == r->kind && shown[k].body == r->body_id);
        n_standing -= (int)shown[k].count;
        shown[k] = shown[--n_shown];
        ++n_removed;
    }
    for (i = 0; i < v->quads_added_count; ++i) {
        const kspcore_scatter_quad* q = &v->quads_added[i];
        const ground_quad* g = find_ground(q->quad_id);
        double sum = 0.0;
        CHECK(v->present == 1 && q->body_id == v->body_id);
        CHECK(q->kind >= 0 && (uint32_t)q->kind < v->kind_count && v->kinds[q->kind].kind == q->kind);
        CHECK(q->instance_count > 0 && q->instance_count <= (uint32_t)v->kinds[q->kind].max_scatter);
        for (k = 0; k < n_shown; ++k) CHECK(shown[k].id != q->id);
        CHECK(g != NULL && memcmp(g->origin, q->origin, sizeof g->origin) == 0);
        for (n = 0; n < q->instance_count; ++n) {
            const kspcore_scatter_instance* in = &q->instances[n];
            const double turn = (double)in->rotation[0] * in->rotation[0] + (double)in->rotation[1] * in->rotation[1] +
                                (double)in->rotation[2] * in->rotation[2] + (double)in->rotation[3] * in->rotation[3];
            CHECK(fabs(turn - 1.0) < 1e-5);
            CHECK(in->scale >= v->kinds[q->kind].min_scale && in->scale <= v->kinds[q->kind].max_scale);
            sum += in->position[0] + 2.0 * in->position[1] + 3.0 * in->position[2] + 1000.0 * in->scale;
            if (n < 10) {
                const double d = off_ground(g, in, v->kinds[q->kind].vertical_offset);
                if (d > worst_off_ground) worst_off_ground = d;
                ++n_checked;
            }
        }
        CHECK(q->id < MAX_IDS && sum != 0.0);
        if (id_sum[q->id] != 0.0) {
            CHECK(id_sum[q->id] == sum);
            ++n_again;
        }
        id_sum[q->id] = sum;
        CHECK(n_shown < MAX_SHOWN);
        shown[n_shown].id = q->id;
        shown[n_shown].kind = q->kind;
        shown[n_shown].body = q->body_id;
        shown[n_shown].quad = q->quad_id;
        shown[n_shown].count = q->instance_count;
        n_standing += (int)q->instance_count;
        ++n_shown;
        ++n_added;
    }
    if (n_shown > max_shown) max_shown = n_shown;
    /* what stands on a ground quad goes with it */
    for (k = 0; k < n_shown; ++k) CHECK(find_ground(shown[k].quad) != NULL);
}

static void fly_frames(int n) {
    int i;
    for (i = 0; i < n; ++i) {
        const double t = now_ms();
        double ms;
        frames(1);
        ms = now_ms() - t;
        frame_ms += ms;
        if (ms > worst_frame_ms) worst_frame_ms = ms;
        ++n_timed;
        take_ground(snap());
        take_scatter();
        if (active() != NULL && active()->altitude > top) top = active()->altitude;
    }
}

static void start_counts(void) {
    n_added = n_removed = n_again = n_checked = max_shown = n_timed = 0;
    frame_ms = worst_frame_ms = worst_off_ground = top = 0.0;
}

static void report(const char* what) {
    printf("%s: scatter quads %d added, %d removed, %d again, %d shown (most %d) with %d instances; %.3f ms per frame, longest %.1f ms (%d frames)", what, n_added,
           n_removed, n_again, n_shown, max_shown, n_standing, n_timed ? frame_ms / n_timed : 0.0, worst_frame_ms, n_timed);
    if (n_checked) printf("; %d instances measured, on the ground to %.4f m", n_checked, worst_off_ground);
    printf("; highest altitude %.0f m\n", top);
}

/* the scene change: the shell throws the old scene's ground away; the frame before the new scene lists the scatter as removed */
static void enter(const char* file) {
    CHECK(kspcore_game_fly_vessel(sim, save_folder, file, -1) == 1);
    n_seen = 0;
    n_ground = 0;
    frames(1);
    take_scatter();
    CHECK(n_shown == 0);
    CHECK(kspcore_scatter(sim)->present == 0);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) == 1);
    take_ground(snap()); /* the new scene comes with a snapshot of its own */
    take_scatter();
}

/* the vessel node 500 m above the plain at 15 S, near 100 E, with this speed over the ground to the east and upwards (the orbit through
 * that state, its southernmost point there; Kerbin's surface turns with 168 m/s) */
static void put_over_plain(kspcore_confignode* v, double east, double up) {
    const double gm = 3.5316e12, r = 601100.0, pi = 3.14159265358979, h = east + 168.0;
    const double sma = 1.0 / (2.0 / r - (h * h + up * up) / gm), p = r * h * r * h / gm, ecc = sqrt(1.0 - p / sma);
    const double nu = acos((p / r - 1.0) / ecc); /* climbing: before the apoapsis */
    const double e = 2.0 * atan(sqrt((1.0 - ecc) / (1.0 + ecc)) * tan(nu / 2.0));
    kspcore_confignode* o;
    put_into_orbit(v, 1, sma, e - ecc * sin(e));
    o = child(v, "ORBIT", 0);
    set_number(o, "ECC", ecc);
    set_number(o, "INC", 15.0);
    set_number(o, "LPE", 270.0 - nu * 180.0 / pi);
    set_number(o, "LAN", -80.0);
    set_value(v, "sit", "FLYING");
}

/* on the ground at (lat, lon), upright, as KSP writes a vessel there for the first time (ProtoVessel.CreateVesselNode,
 * ProtoVessel.cs:848-901): the attitude is the body's own, so the pad's would stand a craft on its nose half a world away, and the saved
 * terrain levels would keep it at the saved height (Vessel.cs:2403-2422) */
static void put_on_ground(kspcore_confignode* v, int ref, double lat, double lon) {
    const double deg = 3.14159265358979 / 180.0;
    const double up[3] = {cos(lat * deg) * cos(lon * deg), sin(lat * deg), cos(lat * deg) * sin(lon * deg)};
    const double n = sqrt(up[2] * up[2] + up[0] * up[0] + (1.0 + up[1]) * (1.0 + up[1]));
    char rot[128];
    snprintf(rot, sizeof rot, "%.9g,0,%.9g,%.9g", up[2] / n, -up[0] / n, (1.0 + up[1]) / n); /* turns +y to `up` */
    set_value(v, "rot", rot);
    set_value(v, "hgt", "-1");
    set_value(v, "nrm", "0,1,0");
    set_value(v, "PQSMin", "0");
    set_value(v, "PQSMax", "0");
    set_value(v, "skipGroundPositioning", "False");
    set_value(v, "vesselSpawning", "True");
    set_number(v, "alt", 0.0);
    set_number(child(v, "ORBIT", 0), "REF", ref);
    set_value(v, "sit", "LANDED");
    set_value(v, "landed", "True");
    set_value(v, "landedAt", "");
    set_value(v, "displaylandedAt", "");
    set_number(v, "lat", lat);
    set_number(v, "lon", lon);
}

static void set(const char* name, const char* value) { CHECK(kspcore_settings_set(name, value) == 1); }

/* The state hash without the asteroids and comets. Which of them appear is drawn from UnityEngine.Random (ScenarioDiscoverableObjects.cs:194),
 * and the scatter seeds that generator for every quad (PQSLandControl's scatter, as in KSP), so the two runs may hold different objects. */
static uint64_t craft_hash(void) {
    kspcore_snapshot_view view = *snap();
    kspcore_vessel_state craft[16];
    uint32_t i;
    CHECK(view.vessel_count <= 16);
    view.vessel_count = craft_in(snap());
    for (i = 0; i < view.vessel_count; ++i) craft[i] = *craft_at(snap(), i);
    view.vessels = craft;
    return kspcore_snapshot_hash(&view);
}

/* flies `file` for n frames, returns that hash of the last one */
static uint64_t flight(const char* file, int n, const char* what) {
    start_counts();
    enter(file);
    fly_frames(20); /* the scene's start is not timed */
    frame_ms = worst_frame_ms = 0.0;
    n_timed = 0;
    fly_frames(n);
    report(what);
    return craft_hash();
}

int main(int argc, char** argv) {
    kspcore_confignode* root;
    kspcore_confignode* v;
    const kspcore_scatter_view* view;
    uint64_t off, on;
    uint32_t k;
    int per_kind[16];
    int instances_on, before;

    start_game(argc, argv, "scatter");
    CHECK(strcmp(kspcore_settings_get("PLANET_SCATTER"), "False") == 0); /* GameSettings.cs:1203-1204 */
    CHECK(strcmp(kspcore_settings_get("PLANET_SCATTER_FACTOR"), "0.5") == 0);
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    enter_flight();
    take_ground(snap());
    start_counts();
    fly_frames(60);
    CHECK(n_added == 0 && kspcore_scatter(sim)->present == 0 && kspcore_scatter(sim)->kind_count == 0);
    CHECK(kspcore_game_quicksave(sim) == 1);
    root = load_save("quicksave");
    v = vessel_node(root, active()->id, NULL);
    CHECK(v != NULL);
    put_on_ground(v, 1, -15.0, 100.0);
    store_save(root, "plain");
    put_on_ground(v, 1, -39.63, 60.41); /* a wood: the most scatter quads of a 10 x 20 degree grid */
    store_save(root, "wood");
    put_over_plain(v, 150.0, 300.0);
    store_save(root, "hop");
    put_into_orbit(v, 2, 260000.0, 0.0);
    put_on_ground(v, 2, 5.0, 30.0);
    store_save(root, "mun");
    kspcore_confignode_release(root);

    /* ---- Kerbin's plain ---- */
    flight("plain", 1, "plain, the scene before");
    off = flight("plain", 200, "plain, scatter off");
    CHECK(n_added == 0);
    set("PLANET_SCATTER", "True");
    fly_frames(20);
    CHECK(n_added == 0 && kspcore_scatter(sim)->present == 0); /* PQS.Start has read the setting (PQS.cs:615) */
    on = flight("plain", 200, "plain, scatter on, factor 0.5");
    view = kspcore_scatter(sim);
    CHECK(view->present == 1 && view->body_id == 1 && view->kind_count == 5);
    CHECK(n_shown > 0 && n_checked > 0);
    CHECK(worst_off_ground < 0.02);
    memset(per_kind, 0, sizeof per_kind);
    for (k = 0; k < (uint32_t)n_shown; ++k) ++per_kind[shown[k].kind];
    for (k = 0; k < view->kind_count; ++k)
        printf("  %-10s mesh %-10s material %-16s shadows %d/%d offset %.2f scale %.2f-%.2f max %d: %d quads\n", view->kinds[k].name,
               view->kinds[k].mesh_name[0] ? view->kinds[k].mesh_name : "(quad)", view->kinds[k].material_name, view->kinds[k].cast_shadows,
               view->kinds[k].receive_shadows, view->kinds[k].vertical_offset, view->kinds[k].min_scale, view->kinds[k].max_scale,
               view->kinds[k].max_scatter, per_kind[k]);
    CHECK(strcmp(view->kinds[0].name, "Tree00") == 0 && strcmp(view->kinds[1].name, "Grass00") == 0 && view->kinds[1].mesh_name[0] == '\0');
    printf("state hash after the flight: %016llx without, %016llx with scatter\n", (unsigned long long)off, (unsigned long long)on);
    CHECK(on == off);

    /* ---- the setting during a flight ---- */
    before = n_shown;
    set("PLANET_SCATTER", "False");
    set("PLANET_SCATTER_FACTOR", "1");
    fly_frames(30);
    CHECK(n_shown == before && kspcore_scatter(sim)->present == 1);
    instances_on = n_standing;
    flight("plain", 20, "plain, off again");
    CHECK(n_added == 0 && n_shown == 0 && kspcore_scatter(sim)->present == 0);
    set("PLANET_SCATTER", "True");
    flight("plain", 200, "plain, scatter on, factor 1");
    CHECK(n_shown >= before && n_standing > instances_on); /* PQSLandControl.cs:829 */

    /* ---- a wood: what it costs ---- */
    set("PLANET_SCATTER", "False");
    flight("wood", 150, "wood, scatter off");
    set("PLANET_SCATTER", "True");
    flight("wood", 150, "wood, scatter on, factor 1");
    CHECK(n_shown > 100);

    /* ---- over the plain ---- */
    set("PLANET_SCATTER_FACTOR", "0.5");
    set("PLANET_SCATTER", "False");
    flight("hop", 1, "hop, the scene before");
    off = flight("hop", 2000, "hop, scatter off");
    set("PLANET_SCATTER", "True");
    on = flight("hop", 2000, "hop, scatter on, factor 0.5");
    CHECK(n_added > 10); /* the scene starts with the ground of the space centre: these come during the flight */
    CHECK(worst_off_ground < 0.02);
    printf("state hash after the hop: %016llx without, %016llx with scatter\n", (unsigned long long)off, (unsigned long long)on);
    CHECK(on == off);

    /* ---- the Mun ---- */
    set("PLANET_SCATTER", "False");
    flight("mun", 60, "Mun, the scene before");
    off = flight("mun", 60, "Mun, scatter off");
    set("PLANET_SCATTER", "True");
    on = flight("mun", 60, "Mun, scatter on, factor 0.5");
    view = kspcore_scatter(sim);
    CHECK(view->present == 1 && view->body_id == 2 && view->kind_count == 1 && strcmp(view->kinds[0].name, "Rock00") == 0);
    CHECK(n_shown > 0 && worst_off_ground < 0.02);
    for (k = 0; k < (uint32_t)n_shown; ++k) CHECK(shown[k].body == 2);
    printf("state hash on the Mun: %016llx without, %016llx with scatter\n", (unsigned long long)off, (unsigned long long)on);
    CHECK(on == off);

    /* ---- the sim ends with scatter shown ---- */
    kspcore_sim_destroy(sim);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    CHECK(kspcore_scatter(sim) == NULL); /* no game yet */
    CHECK(kspcore_scatter(NULL) == NULL);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_scatter: ok\n");
    return 0;
}
