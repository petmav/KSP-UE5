/*
 * WP-UE-10 ctest capi.model_state: pure C consumer of the snapshot's node list (kspcore_frame.h kspcore_node_pose / kspcore_node_detail),
 * the way the Unreal shell applies it: the part type's rig (kspcore_game_part_rig_node) at its default, then the listed nodes on top.
 *
 * The stock Kerbal X on the launch pad. The expected state of every part whose model the repository holds comes from
 * tests/data/wpue10_kerbal_x_model_state.txt, computed from the craft file, the part cfgs, the .mu files and the decompiled C# by
 * tools/wpue10/model_state_reference.py --craft (the format is described there); nothing in it was written by the port:
 *   - at rest: which nodes are not drawn (engine variants, shrouds), the stowed legs and the retracted ladder bit for bit, the Poodle's
 *     shroud riding on the decoupler below, the look-at pistons of the engines;
 *   - the gear action group: the legs deployed and the ladder extended (the craft binds both to it), bit for bit;
 *   - the first stage with a pitch input: the gimbals of the burning engines and the winglets turn, within their ranges, about one axis;
 *     the engines that are not lit do not; without the input everything returns to the default.
 * In every checked frame: a node with no entry is at the default, an entry differs from it, the list is grouped by part and ascending.
 *
 * argv: 1 game_root  2 data_dir  3 reduced_model_dir  4 saves_dir  5 craft path  6 expectations
 */
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kspcore/kspcore_c.h"

static int failures = 0;
#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            ++failures;                                                \
        }                                                              \
    } while (0)

#define KEY_SPACE 32
#define KEY_T 116
#define KEY_W 119
#define KEY_Z 122
#define ACTION_GROUP_GEAR 2 /* KSPActionGroup.cs:13 */
#define FRAME_DT 0.02
#define MAX_NODES 64
#define MAX_TYPES 32

/* ---- the expectations --------------------------------------------------------------------------------------------------------- */
enum { START = 0, GEAR = 1 };
typedef struct node_expectation {
    int hidden, is_free, has_pose[2], has_look, has_ride, has_swing, moves;
    float pose[2][10];
    double look[7], ride[10], swing;
    char ride_part[64];
} node_expectation;
typedef struct part_expectation {
    char name[64];
    int parts, nodes;
    node_expectation node[MAX_NODES];
} part_expectation;
static part_expectation types[MAX_TYPES];
static int type_count = 0, gear_frames = 0;

static int read_doubles(double* out, int n) {
    int i;
    for (i = 0; i < n; ++i) {
        const char* t = strtok(NULL, " \r\n");
        if (t == NULL) return 0;
        out[i] = strtod(t, NULL);
    }
    return 1;
}

static int load_expectations(const char* path) {
    static char line[4096];
    part_expectation* p = NULL;
    FILE* f = fopen(path, "rb");
    if (f == NULL) return 0;
    while (fgets(line, sizeof line, f) != NULL) {
        const char* word = strtok(line, " \r\n");
        int i, n;
        if (word == NULL || strcmp(word, "craft") == 0 || strcmp(word, "end") == 0) continue;
        if (strcmp(word, "gear_frames") == 0) {
            gear_frames = atoi(strtok(NULL, " \r\n"));
        } else if (strcmp(word, "part") == 0) {
            if (type_count == MAX_TYPES) return 0;
            p = &types[type_count++];
            strncpy(p->name, strtok(NULL, " \r\n"), sizeof p->name - 1);
            p->parts = atoi(strtok(NULL, " \r\n"));
            p->nodes = atoi(strtok(NULL, " \r\n"));
            if (p->nodes > MAX_NODES) return 0;
        } else if (p == NULL) {
            return 0;
        } else if (strcmp(word, "hidden") == 0) {
            n = atoi(strtok(NULL, " \r\n"));
            for (i = 0; i < n; ++i) p->node[atoi(strtok(NULL, " \r\n"))].hidden = 1;
        } else if (strcmp(word, "free") == 0) {
            p->node[atoi(strtok(NULL, " \r\n"))].is_free = 1;
        } else if (strcmp(word, "pose") == 0) {
            const int phase = strcmp(strtok(NULL, " \r\n"), "gear") == 0 ? GEAR : START;
            node_expectation* e = &p->node[atoi(strtok(NULL, " \r\n"))];
            e->has_pose[phase] = 1;
            for (i = 0; i < 10; ++i) {
                const uint32_t bits = (uint32_t)strtoul(strtok(NULL, " \r\n"), NULL, 16);
                memcpy(&e->pose[phase][i], &bits, 4);
            }
        } else if (strcmp(word, "look") == 0) {
            node_expectation* e = &p->node[atoi(strtok(NULL, " \r\n"))];
            e->has_look = 1;
            if (!read_doubles(e->look, 7)) return 0;
        } else if (strcmp(word, "ride") == 0) {
            node_expectation* e = &p->node[atoi(strtok(NULL, " \r\n"))];
            e->has_ride = 1;
            strncpy(e->ride_part, strtok(NULL, " \r\n"), sizeof e->ride_part - 1);
            if (!read_doubles(e->ride, 10)) return 0;
        } else if (strcmp(word, "swing") == 0) {
            node_expectation* e = &p->node[atoi(strtok(NULL, " \r\n"))];
            double v[2];
            if (!read_doubles(v, 2)) return 0;
            e->has_swing = 1;
            e->swing = v[0];
            e->moves = v[1] != 0.0;
        } else {
            printf("unknown expectation '%s'\n", word);
            return 0;
        }
    }
    fclose(f);
    return type_count > 0;
}

/* ---- a part's model as the shell keeps it: the rig's default, then the snapshot's entries --------------------------------------- */
typedef struct model {
    int nodes;
    kspcore_part_rig_node rig[MAX_NODES];
    float pose[MAX_NODES][10]; /* local position, rotation, scale */
    int hidden[MAX_NODES], listed[MAX_NODES];
    uint32_t parent_part[MAX_NODES]; /* 0: its rig parent */
} model;

static uint32_t entries_total = 0;

/* applies the entries of `part` to its default model; checks the rules of the list on the way */
static void apply(const kspcore_snapshot_view* s, const kspcore_node_detail* details, size_t detail_count, const kspcore_part_state* part, model* m) {
    uint32_t i;
    size_t cursor = 0;
    int k, last = -1, ended = 0;
    memset(m, 0, sizeof *m);
    m->nodes = kspcore_game_part_rig_node_count(part->model_id);
    CHECK(m->nodes <= MAX_NODES);
    for (k = 0; k < m->nodes; ++k) {
        m->rig[k].struct_size = sizeof m->rig[k];
        CHECK(kspcore_game_part_rig_node(part->model_id, k, &m->rig[k]) == 1);
        memcpy(m->pose[k], m->rig[k].position, 12);
        memcpy(m->pose[k] + 3, m->rig[k].rotation, 16);
        memcpy(m->pose[k] + 7, m->rig[k].scale, 12);
    }
    for (i = 0; i < s->node_count; ++i) {
        const kspcore_node_pose* n = &s->nodes[i];
        const int has_detail = (n->node & (KSPCORE_NODE_SCALED | KSPCORE_NODE_REPARENTED)) != 0;
        const kspcore_node_detail* d = has_detail && cursor < detail_count ? &details[cursor++] : NULL;
        if (has_detail) {
            CHECK(d != NULL);
            if (d == NULL) return;
            CHECK(d->struct_size == sizeof *d);
            CHECK(d->pose_index == i);
        }
        if (n->part_id != part->id) {
            if (last >= 0) ended = 1;
            continue;
        }
        k = KSPCORE_NODE_INDEX(n->node);
        CHECK(n->struct_size == sizeof *n);
        CHECK(!ended);  /* grouped by part */
        CHECK(k > last); /* ascending */
        CHECK(k < m->nodes);
        if (k >= m->nodes) return;
        CHECK(strcmp(n->node_name, m->rig[k].name) == 0);
        last = k;
        m->listed[k] = 1;
        m->hidden[k] = (n->node & KSPCORE_NODE_HIDDEN) != 0;
        memcpy(m->pose[k], n->local_position, 12);
        memcpy(m->pose[k] + 3, n->local_rotation, 16);
        if (d != NULL) {
            memcpy(m->pose[k] + 7, d->local_scale, 12);
            CHECK(((n->node & KSPCORE_NODE_REPARENTED) != 0) == (d->parent_part_id != 0));
            m->parent_part[k] = d->parent_part_id;
        }
        ++entries_total;
    }
    CHECK(cursor == detail_count);
}

static int same(const float* a, const float* b, int n) { /* -0 == 0 */
    int i;
    for (i = 0; i < n; ++i)
        if (!(a[i] == b[i])) return 0;
    return 1;
}
static void default_pose(const model* m, int k, float* out) {
    memcpy(out, m->rig[k].position, 12);
    memcpy(out + 3, m->rig[k].rotation, 16);
    memcpy(out + 7, m->rig[k].scale, 12);
}

static void qmul(const double* a, const double* b, double* out) {
    const double x = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], y = a[3] * b[1] + a[1] * b[3] + a[2] * b[0] - a[0] * b[2],
                 z = a[3] * b[2] + a[2] * b[3] + a[0] * b[1] - a[1] * b[0], w = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
    out[0] = x, out[1] = y, out[2] = z, out[3] = w;
}
static void qrot(const double* q, const double* v, double* out) {
    double p[4], c[4], t[4], r[4];
    p[0] = v[0], p[1] = v[1], p[2] = v[2], p[3] = 0.0;
    c[0] = -q[0], c[1] = -q[1], c[2] = -q[2], c[3] = q[3];
    qmul(q, p, t);
    qmul(t, c, r);
    out[0] = r[0], out[1] = r[1], out[2] = r[2];
}
/* the node's pose in part space: the hierarchy walk every scene graph does */
static void part_space(const model* m, int k, double* pos, double* rot) {
    int i, p;
    for (i = 0; i < 3; ++i) pos[i] = m->pose[k][i];
    for (i = 0; i < 4; ++i) rot[i] = m->pose[k][3 + i];
    for (p = m->rig[k].parent; p >= 0; p = m->rig[p].parent) {
        double q[4], scaled[3];
        for (i = 0; i < 4; ++i) q[i] = m->pose[p][3 + i];
        for (i = 0; i < 3; ++i) scaled[i] = m->pose[p][7 + i] * pos[i];
        qrot(q, scaled, pos);
        for (i = 0; i < 3; ++i) pos[i] += m->pose[p][i];
        qmul(q, rot, rot);
    }
}
/* the largest component difference of two rotations (q and -q are the same) */
static double rotation_difference(const double* a, const double* b) {
    const double sign = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] < 0.0 ? -1.0 : 1.0;
    double worst = 0.0;
    int i;
    for (i = 0; i < 4; ++i)
        if (fabs(sign * a[i] - b[i]) > worst) worst = fabs(sign * a[i] - b[i]);
    return worst;
}
/* degrees between a node's local rotation and its default */
static double swing_of(const model* m, int k) {
    double a[4], b[4], r[4], s;
    int i;
    for (i = 0; i < 4; ++i) a[i] = (i < 3 ? -1.0 : 1.0) * m->rig[k].rotation[i], b[i] = m->pose[k][3 + i];
    qmul(a, b, r);
    s = sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
    return 2.0 * atan2(s, fabs(r[3])) * 57.29577951308232;
}

/* ---- the sim ------------------------------------------------------------------------------------------------------------------- */
static int frame_no = 0;
static const kspcore_snapshot_view* step(kspcore_sim* sim, const int32_t* down, uint32_t down_count, int32_t held) {
    kspcore_input_frame in;
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.screen_width = 1280;
    in.screen_height = 720;
    in.has_focus = 1;
    in.real_time_since_startup = (float)frame_no * 0.02f;
    in.keys_down = down;
    in.keys_down_count = down_count;
    if (held != 0) {
        in.keys_held = &held;
        in.keys_held_count = 1;
    }
    CHECK(kspcore_input_set_frame(sim, &in) == 1);
    if (!kspcore_frame(sim, FRAME_DT)) {
        printf("kspcore_frame failed at %d: %s\n", frame_no, kspcore_last_error());
        ++failures;
    }
    ++frame_no;
    return kspcore_snapshot(sim);
}

static double worst_look = 0.0, worst_ride = 0.0;

/* every part with an expectation against it. `phase`: START or GEAR; `swing`: the pitch key is held */
static void check_parts(kspcore_sim* sim, int phase, int swing, const char* what) {
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    const kspcore_node_detail* details = NULL;
    const size_t detail_count = kspcore_node_details(sim, &details);
    static model m;
    uint32_t i, j;
    int seen[MAX_TYPES], moved = 0, t, k, c;
    memset(seen, 0, sizeof seen);
    CHECK((detail_count == 0) == (details == NULL));
    for (i = 0; i < s->part_count; ++i) {
        const kspcore_part_state* part = &s->parts[i];
        const char* name = kspcore_game_model_name(part->model_id);
        const part_expectation* p = NULL;
        const int before = failures;
        for (t = 0; t < type_count; ++t)
            if (strcmp(types[t].name, name) == 0) {
                p = &types[t];
                ++seen[t];
            }
        apply(s, details, detail_count, part, &m);
        if (p == NULL) {
            CHECK(m.nodes == 0); /* no model in the repository, so no state to send */
            continue;
        }
        CHECK(m.nodes == p->nodes);
        for (k = 0; k < p->nodes && k < m.nodes; ++k) {
            const node_expectation* e = &p->node[k];
            float want[10];
            const int fail0 = failures;
            default_pose(&m, k, want);
            if (m.listed[k]) CHECK(m.hidden[k] || m.parent_part[k] != 0 || !same(m.pose[k], want, 10)); /* only what differs is sent */
            CHECK(m.hidden[k] == e->hidden);
            if (e->has_ride) {
                const kspcore_part_state* other = NULL;
                double q[4], w[4];
                for (j = 0; j < s->part_count; ++j)
                    if (s->parts[j].id == m.parent_part[k]) other = &s->parts[j];
                CHECK(other != NULL);
                if (other != NULL) CHECK(strcmp(kspcore_game_model_name(other->model_id), e->ride_part) == 0);
                for (c = 0; c < 3; ++c) {
                    const double d = fabs(m.pose[k][c] - e->ride[c]);
                    if (d > worst_ride) worst_ride = d;
                    CHECK(d < 5e-5); /* world positions in float32 (up to 100 m from the origin, 2^-17 m a step), a few operations */
                    CHECK(m.pose[k][7 + c] == (float)e->ride[7 + c]);
                }
                for (c = 0; c < 4; ++c) q[c] = m.pose[k][3 + c], w[c] = e->ride[3 + c];
                CHECK(rotation_difference(q, w) < 1e-5);
            } else {
                CHECK(m.parent_part[k] == 0);
                if (e->is_free) {
                } else if (e->has_look) {
                    double pos[3], rot[4], d;
                    part_space(&m, k, pos, rot);
                    d = rotation_difference(rot, e->look + 3);
                    if (d > worst_look) worst_look = d;
                    if (!swing) {
                        CHECK(d < 1e-5);
                        for (c = 0; c < 3; ++c) CHECK(fabs(pos[c] - e->look[c]) < 1e-5);
                    }
                } else if (e->has_swing) {
                    const double a = swing_of(&m, k);
                    if (swing && e->moves) {
                        CHECK(a > 0.0);
                        CHECK(a <= e->swing * 1.0001);
                        if (a > 0.01) ++moved;
                    } else {
                        CHECK(same(m.pose[k], want, 10));
                    }
                } else {
                    if (e->has_pose[phase]) memcpy(want, e->pose[phase], sizeof want);
                    CHECK(same(m.pose[k], want, 10));
                }
            }
            if (failures != fail0) printf("  %s: %s node %d (%s)\n", what, name, k, m.rig[k].name);
        }
        if (failures - before > 20) return;
    }
    for (t = 0; t < type_count; ++t) CHECK(seen[t] == types[t].parts);
    if (swing) CHECK(moved >= 7); /* the pitching gimbals of six LV-T45 and the Mainsail */
    printf("%s: %u node entries, %u details over %u parts%s", what, (unsigned)s->node_count, (unsigned)detail_count, (unsigned)s->part_count, swing ? "" : "\n");
    if (swing) printf(", %d gimbals and control surfaces turned\n", moved);
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    kspcore_sim* sim;
    kspcore_command cmd;
    int32_t keys[2];
    int i;

    /* the older fields are where they were: a shell built against the old header reads the same bytes */
    CHECK(KSPCORE_ABI_VERSION == 2);
    CHECK(sizeof(kspcore_node_pose) == 48);
    CHECK(offsetof(kspcore_node_pose, part_id) == 4);
    CHECK(offsetof(kspcore_node_pose, node_name) == 8);
    CHECK(offsetof(kspcore_node_pose, local_position) == 16);
    CHECK(offsetof(kspcore_node_pose, local_rotation) == 28);
    CHECK(offsetof(kspcore_node_pose, node) == 44);

    if (argc < 7) {
        printf("usage: capi_model_state game_root data_dir reduced_model_dir saves_dir craft expectations\n");
        return 2;
    }
    CHECK(load_expectations(argv[6]));
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.guid_seed = 4242u;  /* repeatable ids (WP-FIX-11) */
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = argv[4];
    CHECK(kspcore_game_init(&cfg) == 1);
    CHECK(kspcore_game_load_database(NULL, NULL) == 1);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    if (sim == NULL || failures) return 1;
    CHECK(kspcore_node_details(sim, NULL) == 0);
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "model_state_test") == 1);
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    CHECK(kspcore_frame(sim, FRAME_DT) == 1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT) == 1);
    if (failures) {
        printf("%s\n", kspcore_last_error());
        return 1;
    }

    for (i = 0; i < 30; ++i) step(sim, NULL, 0, 0);
    check_parts(sim, START, 0, "on the pad");

    memset(&cmd, 0, sizeof cmd);
    cmd.struct_size = sizeof cmd;
    cmd.kind = KSPCORE_CMD_ACTION_GROUP;
    cmd.i0 = ACTION_GROUP_GEAR;
    CHECK(kspcore_commands_submit(sim, &cmd, 1) == 1);
    for (i = 0; i < gear_frames + 10; ++i) step(sim, NULL, 0, 0);
    check_parts(sim, GEAR, 0, "gear group");

    keys[0] = KEY_Z; /* full throttle */
    keys[1] = KEY_SPACE;
    step(sim, keys, 2, KEY_Z);
    for (i = 0; i < 20; ++i) step(sim, NULL, 0, KEY_W);
    check_parts(sim, GEAR, 1, "pitching");
    for (i = 0; i < 60; ++i) step(sim, NULL, 0, 0);
    check_parts(sim, GEAR, 0, "input released");

    printf("%u node entries applied; worst look-at rotation component %.3g, worst shroud offset %.3g m\n", (unsigned)entries_total, worst_look, worst_ride);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("%d frames, %s\n", frame_no, failures ? "FAILED" : "all checks passed");
    return failures ? 1 : 0;
}
