/*
 * WP-UE-16b ctest capi.fx: the effects view of the C ABI (kspcore_fx.h) on the stock Ariane 5 through a scripted flight: launch,
 * throttle sweep, staging, pause, solid booster burn-out and separation, core flame-out. The program writes a dump: the calls the
 * modules and the host made on the parts' effects (the test ABI's observer) and, after every frame, the view. tools/wpue16b/
 * fx_reference.py replays the calls on its own model of KSP's effect classes and compares every view row (ctest capi.fx_reference).
 *
 *     capi_fx <game root> <data dir> <tests data dir> <saves dir> <craft> <dump> [<extraction root>]
 *
 * WP-UE-16c: the legacy fx_* objects too (ctest capi.fx_legacy, the stock Kerbal X, whose engines have only those; with <extraction root>
 * the SYNTHETIC prefab data of tests/data/wpue16c).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_fx.h"
#include "kspcore/kspcore_game.h"
#include "kspcore/kspcore_test.h"

static int failures = 0;
#define CHECK(cond)                                                  \
    do {                                                             \
        if (!(cond)) {                                               \
            printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                              \
        }                                                            \
    } while (0)

#define KEY_SPACE 32

static FILE* dump;
static int frame_no = 0;
static int max_emitting = 0, max_playing = 0, stop_events = 0, burst_events = 0;
static int max_legacy_playing = 0, max_lights_on = 0, legacy_plays = 0;

static unsigned int bits(float f) {
    unsigned int u;
    memcpy(&u, &f, 4);
    return u;
}

/* (part, object) -> prefab of the legacy objects seen: an id keeps its object while the part lives */
static struct {
    uint32_t part, id;
    char prefab[64];
} seen[8192];
static int seen_count = 0;

static void legacy_rows(const kspcore_fx_view* v) {
    uint32_t i, j;
    int k, playing = 0, lights = 0;
    for (i = 0; i < v->legacy_count; ++i) {
        const kspcore_fx_legacy* o = &v->legacy[i];
        CHECK(o->struct_size == sizeof(kspcore_fx_legacy));
        for (j = 0; j < i; ++j) CHECK(!(v->legacy[j].part_id == o->part_id && v->legacy[j].object_id == o->object_id));
        for (k = 0; k < seen_count; ++k)
            if (seen[k].part == o->part_id && seen[k].id == o->object_id) break;
        if (k < seen_count) {
            CHECK(strcmp(seen[k].prefab, o->prefab) == 0);
        } else if (seen_count < 8192) {
            seen[seen_count].part = o->part_id;
            seen[seen_count].id = o->object_id;
            strncpy(seen[seen_count].prefab, o->prefab, sizeof seen[0].prefab - 1);
            ++seen_count;
        }
        if (o->flags & KSPCORE_FX_LEGACY_PLAYING) ++playing;
        if (o->flags & KSPCORE_FX_LEGACY_ENABLED) ++lights;
        fprintf(dump, "L\t%u|%s|%s|%s|%d|%u|%d|%d|%s|%08x|%08x|%08x|%08x|%08x|%08x|%u|", o->part_id, o->prefab, o->object_path, o->groups,
                o->kind, o->flags, o->node, o->transform_index, o->transform_name, bits(o->power), bits(o->start_size_min),
                bits(o->start_size_max), bits(o->start_lifetime_min), bits(o->start_lifetime_max), bits(o->intensity), o->plays);
        fprintf(dump, "%08x|%08x|%08x|%08x|%08x|%08x|%08x|%08x|%08x|%08x\n", bits(o->local_position[0]), bits(o->local_position[1]),
                bits(o->local_position[2]), bits(o->local_rotation[0]), bits(o->local_rotation[1]), bits(o->local_rotation[2]),
                bits(o->local_rotation[3]), bits(o->local_scale[0]), bits(o->local_scale[1]), bits(o->local_scale[2]));
    }
    if (playing > max_legacy_playing) max_legacy_playing = playing;
    if (lights > max_lights_on) max_lights_on = lights;
}

static void observe(void* user, uint32_t part, int group, const char* name, const char* op, int has_a, float a, float b, int idx) {
    (void)user;
    fprintf(dump, "C\t%d\t%u\t%s\t%s\t%d\t%08x\t%08x\t%d\n", group, part, name, op, has_a, bits(a), bits(b), idx);
}

static uint32_t known_parts[512];
static int known_count = 0;

/* the parts not seen yet: their part type and the rig nodes of their models (the transforms the effects ride on) */
static void new_parts(kspcore_sim* sim) {
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    uint32_t i;
    int k, n;
    for (i = 0; i < s->part_count; ++i) {
        const kspcore_part_state* p = &s->parts[i];
        for (k = 0; k < known_count; ++k)
            if (known_parts[k] == p->id) break;
        if (k < known_count || known_count >= 512) continue;
        known_parts[known_count++] = p->id;
        fprintf(dump, "P\t%u\t%s\n", p->id, kspcore_game_model_name(p->model_id));
        for (n = 0; n < kspcore_game_part_rig_node_count(p->model_id); ++n) {
            kspcore_part_rig_node node;
            memset(&node, 0, sizeof node);
            node.struct_size = sizeof node;
            if (kspcore_game_part_rig_node(p->model_id, n, &node)) fprintf(dump, "N\t%u\t%d\t%d\t%s\n", p->id, n, node.parent, node.name);
        }
    }
}

static void view_rows(kspcore_sim* sim) {
    const kspcore_fx_view* v = kspcore_fx(sim);
    uint32_t i;
    int emitting = 0, playing = 0;
    CHECK(v != NULL && v->struct_size == sizeof(kspcore_fx_view));
    if (v == NULL) return;
    {
        const kspcore_snapshot_view* s = kspcore_snapshot(sim);
        fprintf(dump, "S");
        for (i = 0; i < s->part_count; ++i) fprintf(dump, "\t%u", s->parts[i].id);
        fprintf(dump, "\n");
    }
    for (i = 0; i < v->emitter_count; ++i) {
        const kspcore_fx_emitter* e = &v->emitters[i];
        if (e->flags & KSPCORE_FX_EMIT) ++emitting;
        fprintf(dump, "E\t%u|%s|%s|%s|%d|%d|%u|%d|%d|%08x|%08x|%08x|%08x|%08x|%08x|%08x|%08x\n", e->part_id, e->effect_name, e->class_name, e->model,
                e->emitter_index, e->node, e->flags, e->min_emission, e->max_emission, bits(e->min_energy), bits(e->max_energy),
                bits(e->velocity[0]), bits(e->velocity[1]), bits(e->velocity[2]), bits(e->emission_power), bits(e->energy_power), bits(e->speed_power));
    }
    for (i = 0; i < v->audio_count; ++i) {
        const kspcore_fx_audio* a = &v->audio[i];
        if (a->flags & KSPCORE_FX_AUDIO_PLAYING) ++playing;
        fprintf(dump, "A\t%u|%u|%s|%d|%08x|%08x|%08x|%08x|%08x|%u\n", a->part_id, a->flags, a->clip, a->node, bits(a->volume), bits(a->pitch),
                bits(a->spatial_blend), bits(a->min_distance), bits(a->max_distance), a->plays);
    }
    legacy_rows(v);
    for (i = 0; i < v->event_count; ++i) {
        const kspcore_fx_event* x = &v->events[i];
        if (x->kind == KSPCORE_FX_EVENT_LEGACY_PLAY) ++legacy_plays;
        if (x->kind == KSPCORE_FX_EVENT_AUDIO_STOP) ++stop_events;
        if (x->kind == KSPCORE_FX_EVENT_BURST) ++burst_events;
        fprintf(dump, "X\t%u|%d|%d|%s|%08x|%08x|%08x\n", x->part_id, x->kind, x->emitter_index, x->clip, bits(x->volume), bits(x->pitch),
                bits(x->power));
    }
    if (emitting > max_emitting) max_emitting = emitting;
    if (playing > max_playing) max_playing = playing;
    fprintf(dump, "V\t%d\n", frame_no);
}

static void frame(kspcore_sim* sim, int key) {
    kspcore_input_frame in;
    int32_t down[1];
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.screen_width = 1280;
    in.screen_height = 720;
    in.has_focus = 1;
    in.real_time_since_startup = (float)++frame_no * 0.02f;
    if (key) {
        down[0] = key;
        in.keys_down = down;
        in.keys_down_count = 1;
    }
    CHECK(kspcore_input_set_frame(sim, &in) == 1);
    if (!kspcore_frame(sim, 0.02)) {
        printf("kspcore_frame failed: %s\n", kspcore_last_error());
        ++failures;
    }
    new_parts(sim);
    view_rows(sim);
}

static void frames(kspcore_sim* sim, int n) {
    while (n-- > 0) frame(sim, 0);
}

static void command(kspcore_sim* sim, int kind, int i0, double d0) {
    kspcore_command c;
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    c.kind = kind;
    c.i0 = i0;
    c.d0 = d0;
    CHECK(kspcore_commands_submit(sim, &c, 1) == 1);
}

static uint32_t active_parts(kspcore_sim* sim) {
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    uint32_t i;
    for (i = 0; i < s->vessel_count; ++i)
        if (s->vessels[i].id == s->frame.active_vessel_id) return s->vessels[i].part_count;
    return 0;
}

int main(int argc, char** argv) {
    kspcore_game_config cfg;
    kspcore_sim* sim;
    int i, stage, quiet, lastStage;
    uint32_t parts0;
    int legacy;
    if (argc < 7) return 2;
    legacy = argc > 7;
    memset(&cfg, 0, sizeof cfg);
    cfg.struct_size = sizeof cfg;
    cfg.guid_seed = 4242u;  /* repeatable ids (WP-FIX-11) */
    cfg.game_root = argv[1];
    cfg.data_dir = argv[2];
    cfg.reduced_model_dir = argv[3];
    cfg.saves_dir = argv[4];
    cfg.extraction_root = legacy ? argv[7] : NULL;
    cfg.physics_threads = 1;
    cfg.pqs_height_threads = 1;
    dump = fopen(argv[6], "wb");
    CHECK(dump != NULL);
    CHECK(kspcore_game_init(&cfg) == 1);
    CHECK(kspcore_game_load_database(NULL, NULL) == 1);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    kspcore_test_fx_observe(observe, NULL);
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "fx") == 1);
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    CHECK(kspcore_frame(sim, 0.02) == 1);
    if (!kspcore_scene_loaded(sim, KSPCORE_SCENE_FLIGHT)) {
        printf("scene: %s\n", kspcore_last_error());
        return 1;
    }
    new_parts(sim);
    view_rows(sim);
    parts0 = active_parts(sim);
    printf("%s: %u parts on the pad\n", argv[5], parts0);
    frames(sim, 50);
    /* the Kerbal X has no solids: it leaves the pad at full throttle with the one launch staging (the Ariane 5 first ignites at zero) */
    command(sim, KSPCORE_CMD_THROTTLE, 0, legacy ? 1.0 : 0.0);
    command(sim, KSPCORE_CMD_SAS_ENABLE, 1, 0.0);
    frames(sim, 10);
    /* engine start: the first stages of the stack */
    for (stage = 0; stage < (legacy ? 1 : 2); ++stage) {
        frame(sim, KEY_SPACE);
        frames(sim, 60);
    }
    if (legacy) frames(sim, 400); /* climb clear of the pad before the sweep */
    /* throttle sweep */
    for (i = 0; i <= 10; ++i) {
        command(sim, KSPCORE_CMD_THROTTLE, 0, i / 10.0);
        frames(sim, 8);
    }
    command(sim, KSPCORE_CMD_THROTTLE, 0, 0.35);
    frames(sim, 20);
    command(sim, KSPCORE_CMD_THROTTLE, 0, 1.0);
    frames(sim, 30);
    /* pause and resume */
    command(sim, KSPCORE_CMD_PAUSE, 1, 0.0);
    frames(sim, 15);
    command(sim, KSPCORE_CMD_PAUSE, 0, 0.0);
    frames(sim, 15);
    /* the boosters burn out; then stage until they are gone */
    for (i = 0; i < 3600 && !(stop_events > 0 && i > 3000); ++i) frame(sim, 0);
    lastStage = 0;
    for (stage = 0; stage < 3 && lastStage < 2; ++stage) {
        const uint32_t before = active_parts(sim);
        frame(sim, KEY_SPACE);
        frames(sim, 80);
        if (active_parts(sim) + 2 < before) ++lastStage;
        printf("  staged: %u -> %u parts\n", before, active_parts(sim));
    }
    /* run the core stage dry: no emitter emits for a while */
    for (i = 0, quiet = 0; i < 9000 && quiet < 100; ++i) {
        const kspcore_fx_view* v;
        uint32_t k;
        int emit = 0;
        frame(sim, 0);
        v = kspcore_fx(sim);
        for (k = 0; k < v->emitter_count; ++k)
            if ((v->emitters[k].flags & KSPCORE_FX_EMIT) && v->emitters[k].emission_power > 0.0f) emit = 1;
        quiet = emit ? 0 : quiet + 1;
    }
    printf("frames %d, parts at the end %u, at most %d emitting emitters and %d playing sources, %d stop events, %d bursts\n", frame_no,
           active_parts(sim), max_emitting, max_playing, stop_events, burst_events);
    printf("legacy: at most %d playing systems and %d enabled lights, %d play events, %d objects seen\n", max_legacy_playing,
           max_lights_on, legacy_plays, seen_count);
    if (legacy) {
        CHECK(max_legacy_playing > 0);
        CHECK(max_lights_on > 0);
        CHECK(legacy_plays > 0);
    } else {
        CHECK(max_emitting > 0);
    }
    CHECK(max_playing > 0);
    CHECK(burst_events > 0);
    CHECK(active_parts(sim) < parts0);
    kspcore_test_fx_observe(NULL, NULL);
    fclose(dump);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.fx: %d failures\n", failures);
    return failures != 0;
}
