/*
 * WP-FIX-17: a kerbal can hold on to a telescopic ladder only while it is out (RetractableLadder.cs:162-196: the ladder's trigger collider is enabled in the state
 * "Extended" and in no other), through the C ABI.
 *
 * SYNTHETIC models: the pod with one hatch, on top, and the kerbal are those of tools/wp32b/make_test_data.py; the ladder's .mu is written here: a small box and a
 * trigger ("ladderCollider", tag Ladder) that stands around the hatch, and a clip "Retract" of half a second that moves nothing solid. A kerbal that leaves the
 * hatch takes hold of a ladder it stands in (KerbalEVA.autoGrabLadderOnStart).
 *
 *   in       the ladder as launched ("Retracted"): the kerbal finds none
 *   out      extended first: the kerbal hangs on it; then the ladder goes in and it lets go (KerbalEVA.cs:4065 On_LadderEnd: !currentLadder.enabled)
 *
 *   capi_retracted_ladder <game_root> <data_dir> <work dir> <saves_dir> <unused> <extraction_root: tests/data/wp32b>
 */
#include "capi_followups_common.h"
#include "capi_mu_writer.h"
#include "kspcore/kspcore_eva.h"

#define HATCH_TOP 1.0 /* m over the pod's origin (make_test_data.py TOP_HATCH_Y) */
#define CLIP_SECONDS 0.5

static void write_ladder(const char* path) {
    CHECK((mu = fopen(path, "wb")) != NULL);
    i32(76543), i32(5), str("kspcore ladder test");
    node("ladderTelescopic", 0.0, 0.0, 0.0);
    child_begin();
    node("TelusBay", 0.0, 0.0, 0.0);
    clip("Retract", 1);
    curve("step", "m_LocalPosition.y", CLIP_SECONDS, -1.0, 0.0);
    clip_end();
    box(0.1, 0.1, 0.1, 0.0, 0.0, 0.0);
    child_begin();
    node("step", 0.0, 0.0, 0.0);
    child_end();
    child_end();
    child_begin();
    node("ladderCollider", 0.0, HATCH_TOP + 1.0, 0.0);
    i32(24), str("Ladder"), i32(21); /* TagAndLayer */
    i32(28), flag(1), vec(3.0, 4.0, 3.0), vec(0.0, 0.0, 0.0);
    child_end();
    fclose(mu);
}

static void copy_file(const char* from, const char* to) {
    char bytes[4096];
    size_t n;
    FILE *in = fopen(from, "rb"), *out = fopen(to, "wb");
    CHECK(in != NULL && out != NULL);
    while ((n = fread(bytes, 1, sizeof bytes, in)) > 0) CHECK(fwrite(bytes, 1, n, out) == n);
    fclose(in);
    fclose(out);
}

static void write_model_folder(const char* dir, const char* pod) {
    char path[1024];
    FILE* f;
    MAKE_DIR(dir);
    snprintf(path, sizeof path, "%s/ladder.mu", dir);
    write_ladder(path);
    snprintf(path, sizeof path, "%s/pod.mu", dir);
    copy_file(pod, path);
    snprintf(path, sizeof path, "%s/mucollider_reference.json", dir);
    CHECK((f = fopen(path, "wb")) != NULL);
    fprintf(f, "{\"parts\": {\"mk1-3pod\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Command/Mk1-3Pod/Mk1-3.mu\"}, \"reduced\": {\"file\": \"pod.mu\"}},\n"
               " \"telescopicLadder\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Utility/ladderTelescopic/model.mu\"}, \"reduced\": {\"file\": \"ladder.mu\"}}}}\n");
    fclose(f);
}

static void write_craft(const char* path) {
    FILE* f = fopen(path, "wb");
    CHECK(f != NULL);
    fprintf(f, "ship = Ladder\nversion = 1.12.5\ndescription = \ntype = VAB\nsize = 4,4,4\n");
    craft_part(f, "mk1-3pod_100", 0.0, 0.0, -1, "\tlink = telescopicLadder_101\n", "");
    craft_part(f, "telescopicLadder_101", 0.0, 0.0, -1, "\tsrfN = srfAttach,mk1-3pod_100\n", "");
    fclose(f);
}

static uint32_t kerbal, pod, ladder;
static kspcore_eva_state eva;

static void look(const char* when) {
    memset(&eva, 0, sizeof eva);
    eva.struct_size = sizeof eva;
    CHECK(kspcore_eva_get_state(sim, kerbal, &eva) == 1);
    printf("%-34s %s%s%s\n", when, eva.fsm_state, (eva.flags & KSPCORE_EVA_ON_LADDER) ? ", on the ladder" : "", (eva.flags & KSPCORE_EVA_LADDER_IN_REACH) ? ", ladder in reach" : "");
}

static uint32_t part_named(const char* name) {
    const kspcore_snapshot_view* s = snap();
    uint32_t i;
    for (i = 0; i < s->part_count; ++i)
        if (strcmp(kspcore_game_model_name(s->parts[i].model_id), name) == 0) return s->parts[i].id;
    return 0;
}

static void launch(const char* craft) {
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(60);
    pod = part_named("mk1-3pod"), ladder = part_named("telescopicLadder");
    CHECK(pod != 0 && ladder != 0);
}

static void leave(void) {
    int i;
    kerbal = kspcore_eva_start(sim, pod, 0, KSPCORE_EVA_ANY_HATCH);
    if (kerbal == 0) printf("refused: %s\n", kspcore_eva_refusal(sim));
    CHECK(kerbal != 0);
    for (i = 0; i < 25; ++i) frames(1);
    look("out of the hatch");
    CHECK((eva.flags & KSPCORE_EVA_READY) != 0);
}

int main(int argc, char** argv) {
    char craft[1024], models[1024], pod_model[1024];
    char* args[6];
    int i;
    CHECK(argc == 7);
    MAKE_DIR(argv[3]);
    snprintf(models, sizeof models, "%s/model", argv[3]);
    snprintf(pod_model, sizeof pod_model, "%s/capped/pod.mu", argv[6]);
    write_model_folder(models, pod_model);
    snprintf(craft, sizeof craft, "%s/ladder.craft", argv[3]);
    write_craft(craft);
    for (i = 0; i < 6; ++i) args[i] = argv[i];
    args[3] = models;
    extraction_root = argv[6];
    start_game(6, args, "ladder_in");

    launch(craft);
    leave();
    CHECK((eva.flags & (KSPCORE_EVA_ON_LADDER | KSPCORE_EVA_LADDER_IN_REACH)) == 0);

    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "ladder_out") == 1); /* the first ship still has the crew */
    save_folder = "ladder_out";
    launch(craft);
    CHECK(part_with_button(active()->id, "Extend", 0) == ladder);
    command(KSPCORE_CMD_PART_EVENT, (int)ladder, 0, 0.0, 0.0, "Extend");
    frames(50);
    CHECK(part_with_button(active()->id, "Retract", 0) == ladder);
    leave();
    CHECK((eva.flags & KSPCORE_EVA_ON_LADDER) != 0 && eva.ladder_part_id == ladder);
    CHECK(snap()->frame.active_vessel_id == (int32_t)kerbal);
    command(KSPCORE_CMD_PART_EVENT, (int)ladder, 0, 0.0, 0.0, "Retract");
    frames(10);
    look("the ladder goes in");
    CHECK((eva.flags & (KSPCORE_EVA_ON_LADDER | KSPCORE_EVA_LADDER_IN_REACH)) == 0);
    frames(100);
    look("two seconds later");
    CHECK((eva.flags & (KSPCORE_EVA_ON_LADDER | KSPCORE_EVA_LADDER_IN_REACH)) == 0);

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("OK\n");
    return 0;
}
