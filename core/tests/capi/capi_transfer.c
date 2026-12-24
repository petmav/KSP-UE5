/*
 * WP-07b: the maneuver tool through the C ABI in a hosted flight (kspcore_transfer.h). Kerbal 1 in a circular 200 km orbit of Kerbin:
 * open the window, the target list, a search for the Mun a slice per frame, cancel and recalculate, the Create button (the node is
 * on the flight plan and the map's patched conics reach the Mun), warp to the departure, close.
 *
 *   capi_transfer <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft>
 */
#include "capi_followups_common.h"
#include "kspcore/kspcore_transfer.h"

static const kspcore_transfer_view* view(void) {
    const kspcore_transfer_view* v = kspcore_transfer_get(sim);
    CHECK(v != NULL && v->struct_size == sizeof *v);
    return v;
}

/* the row of the target list for a body (snapshot name); a moon of the vessel's body is marked "* " */
static int32_t target_named(const char* name) {
    const kspcore_snapshot_view* s = snap();
    const kspcore_transfer_view* v;
    uint32_t i, k;
    int32_t id = -1;
    for (i = 0; i < s->body_count; ++i)
        if (strcmp(s->bodies[i].name, name) == 0) id = s->bodies[i].id;
    v = view();
    for (k = 0; k < v->target_count; ++k)
        if (v->targets[k].body_id == id) return id;
    printf("no target %s\n", name);
    CHECK(0);
    return -1;
}

static int finish(void) {
    int i;
    for (i = 0; i < 20000 && view()->running; ++i) frames(1);
    return i;
}

int main(int argc, char** argv) {
    const kspcore_transfer_view* v;
    int32_t mun;
    int i, ticks, progressed = 0;
    double departure;

    start_game(argc, argv, "transfer");
    make_orbit_save(argv[5]);
    fly("orbit", 0);
    frames(100);
    v = view();
    CHECK(v->valid == 1 && v->available == 1 && v->open == 0 && v->target_count == 0);

    command(KSPCORE_CMD_TRANSFER_OPEN, 1, 0, 0.0, 0.0, NULL);
    frames(3);
    v = view();
    CHECK(v->open == 1 && v->error_state == 0 && v->target_count == 8 && v->position_count == 1);
    for (i = 0; i < (int)v->target_count; ++i)
        printf("  target %-10s window %s .. %s\n", v->targets[i].label, v->targets[i].window_start_text, v->targets[i].window_end_text);
    mun = target_named("Mun");
    command(KSPCORE_CMD_TRANSFER_TARGET, mun, 0, 0.0, 0.0, NULL);
    frames(2);
    ticks = 2 + finish();
    v = view();
    printf("Mun: state %d after %d frames, found %d, dv %s, departure %s, duration %s, help '%s'\n", v->state, ticks, v->found_intercept,
           v->departure_dv_text, v->departure_text, v->duration_text, v->help_text);
    CHECK(v->state == KSPCORE_TRANSFER_COMPLETE && v->target_body == mun && v->found_intercept == 1 && v->create_enabled == 1);
    CHECK(v->departure_dv > 750.0 && v->departure_dv < 800.0 /* Hohmann from 200 km: 776 m/s */ && v->departure_ut > snap()->frame.ut);
    CHECK(v->departure_text[0] != 0 && v->low_circularization_text[0] != 0);

    /* cancel in the middle of a search for Duna, then recalculate */
    command(KSPCORE_CMD_TRANSFER_TARGET, target_named("Duna"), 0, 0.0, 0.0, NULL);
    frames(30);
    v = view();
    CHECK(v->running == 1 && v->state == KSPCORE_TRANSFER_CALCULATING && v->create_enabled == 0 && v->state_text[0] != 0);
    progressed = v->progress;
    frames(30);
    CHECK(view()->progress > progressed);
    command(KSPCORE_CMD_TRANSFER_CANCEL, 0, 0, 0.0, 0.0, NULL);
    frames(3);
    v = view();
    CHECK(v->running == 0 && v->state == KSPCORE_TRANSFER_FAILED && v->create_enabled == 0 && v->help_text[0] != 0);
    command(KSPCORE_CMD_TRANSFER_CREATE, 0, 0, 0.0, 0.0, NULL);
    frames(3);
    CHECK(view()->node_created == 0 && kspcore_view_burn(sim)->shown == 0);
    command(KSPCORE_CMD_TRANSFER_RECALCULATE, 0, 0, 0.0, 0.0, NULL);
    frames(2);
    ticks = 2 + finish();
    v = view();
    printf("Duna: state %d after %d frames, found %d, dv %s, departure %s, correction %d\n", v->state, ticks, v->found_intercept,
           v->departure_dv_text, v->departure_text, v->correction_required);
    CHECK(v->state == KSPCORE_TRANSFER_COMPLETE);

    command(KSPCORE_CMD_TRANSFER_TARGET, mun, 0, 0.0, 0.0, NULL);
    frames(2);
    finish();
    v = view();
    CHECK(v->state == KSPCORE_TRANSFER_COMPLETE);
    departure = v->departure_ut;
    command(KSPCORE_CMD_TRANSFER_CREATE, 0, 0, 0.0, 0.0, NULL);
    frames(5);
    v = view();
    CHECK(v->question == KSPCORE_TRANSFER_QUESTION_NONE && v->node_created == 1);
    CHECK(kspcore_view_burn(sim)->shown == 1);
    printf("node: departure UT %.1f, burn starts in %.1f s\n", departure, kspcore_view_burn(sim)->start_burn_in);
    CHECK(kspcore_view_burn(sim)->start_burn_in > departure - snap()->frame.ut - 60.0);

    command(KSPCORE_CMD_TRANSFER_WARP, 0, 0, 0.0, 0.0, NULL);
    for (i = 0; i < 3000 && (i < 50 || snap()->frame.warp_index != 0 || snap()->frame.warp_rate != 1.0f); ++i) frames(1);
    printf("warped: %.1f s before the departure\n", departure - snap()->frame.ut);
    CHECK(departure - snap()->frame.ut > 0.0 && departure - snap()->frame.ut < 200.0);

    command(KSPCORE_CMD_TRANSFER_OPEN, 0, 0, 0.0, 0.0, NULL);
    frames(3);
    CHECK(view()->open == 0 && view()->running == 0);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.transfer: passed\n");
    return 0;
}
