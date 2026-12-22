#include "capi_followups_common.h"
#include "kspcore/kspcore_eva.h"

static void hold(const int32_t* keys, int32_t n, int count) {
    int i;
    for (i = 0; i < count; ++i) {
        kspcore_input_frame in;
        memset(&in, 0, sizeof in);
        in.struct_size = sizeof in;
        in.screen_width = 1280;
        in.screen_height = 720;
        in.has_focus = 1;
        real_time += 0.02f;
        in.real_time_since_startup = real_time;
        in.keys_down = keys;
        in.keys_down_count = i == 0 ? n : 0;
        in.keys_held = keys;
        in.keys_held_count = n;
        CHECK(kspcore_input_set_frame(sim, &in) == 1);
        CHECK(kspcore_frame(sim, 0.02) == 1);
        collect();
    }
}

static uint32_t kerbal;
static kspcore_eva_state st;
static void show(const char* what) {
    int i;
    double b[3] = {0, 0, 0};
    memset(&st, 0, sizeof st);
    st.struct_size = sizeof st;
    if (kspcore_eva_get_state(sim, kerbal, &st) != 1) { printf("%-10s no kerbal (%s)\n", what, kspcore_last_error()); return; }
    {
        const kspcore_vessel_state* v = vessel((int32_t)kerbal);
        if (v) body_fixed(v->root_position, b);
        printf("%-10s flags %5x state '%s' %.2f anim %s %.2f spd %.3f h %.3f fuel %.3f/%.1f alt %.3f vs %.3f ss %.3f sit %d act %d pos %.3f %.3f %.3f\n", what, st.flags, st.fsm_state, st.state_time, st.animation,
               st.animation_time, st.speed, st.height_from_ground, st.propellant, st.propellant_max, v ? v->altitude : -1, v ? v->vertical_speed : 0, v ? v->surface_speed : 0, v ? v->situation : 0,
               v != NULL && snap()->frame.active_vessel_id == v->id, b[0], b[1], b[2]);
    }
    for (i = 0; i < n_seen; ++i) if (seen[i].kind == KSPCORE_EVENT_SCREEN_MESSAGE) printf("    msg: %s\n", seen[i].text);
    n_seen = 0;
}

static void on_log(int level, const char* message, void* user) { (void)user; if (level > 0) printf("LOG%d %s\n", level, message); }

int main(int argc, char** argv) {
    int i;
    uint32_t pod = 0;
    const kspcore_snapshot_view* s;
    extraction_root = argc > 3 ? argv[3] : NULL;
    start_game(argc, argv, "eva");
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    enter_flight();
    frames(60);
    s = snap();
    for (i = 0; i < (int)s->part_count; ++i)
        if (strcmp(kspcore_game_model_name(s->parts[i].model_id), "mk1-3pod") == 0) {
            pod = s->parts[i].id;
            printf("pod %u alt %.4f\n", pod, sqrt(s->parts[i].position[0] * s->parts[i].position[0] + s->parts[i].position[1] * s->parts[i].position[1] + s->parts[i].position[2] * s->parts[i].position[2]) - 600000.0);
        }
    kspcore_set_log_callback(on_log, NULL);
    for (i = 0; i < 3; ++i) { kerbal = kspcore_eva_start(sim, pod, i, KSPCORE_EVA_ANY_HATCH); if (kerbal) break; printf("start: %s | %s\n", kspcore_last_error(), kspcore_eva_refusal(sim)); }
    CHECK(kerbal != 0);
    show("start");
    for (i = 0; i < 10; ++i) { frames(1); show("f"); }
    for (i = 0; i < 10; ++i) { frames(20); show("20f"); }
    { const int32_t s_key = 115; for (i = 0; i < 40 && !(st.flags & 8 ); ++i) { hold(&s_key, 1, 50); show("S"); if (strstr(st.fsm_state, "End")) break; } }
    printf("prompts: %s\n", st.prompts);
    tap(KEY_SPACE);
    for (i = 0; i < 12; ++i) { frames(20); show("jumped"); }
    { const int32_t s_key = 119; for (i = 0; i < 4; ++i) { hold(&s_key, 1, 50); show("W"); } }
    frames(50); show("stop");
    { const int32_t s_key = 115; for (i = 0; i < 20; ++i) { hold(&s_key, 1, 10); show("S"); if (strstr(st.prompts, "rab")) break; } }
    printf("prompts: %s\n", st.prompts);
    frames(20); show("stop"); printf("prompts: %s\n", st.prompts);
    tap(102);
    for (i = 0; i < 6; ++i) { frames(20); show("grab"); }
    { const int32_t s_key = 119; for (i = 0; i < 80; ++i) { hold(&s_key, 1, 50); show("up"); if (strstr(st.fsm_state, "End") || strstr(st.prompts, "oard")) break; } }
    printf("prompts: %s\n", st.prompts);
    tap(98); frames(3); show("board");
    { const kspcore_vessel_state* v = vessel(snap()->frame.active_vessel_id); printf("active %d crew %d\n", snap()->frame.active_vessel_id, v ? (int)v->situation : -1); }
    kspcore_game_shutdown();
    return 0;
}
