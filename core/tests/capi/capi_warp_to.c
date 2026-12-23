/*
 * WP-UE-14c: the "warp to" button of the burn panel (NavBallBurnVector.cs:616 -> TimeWarp.WarpTo, TimeWarp.cs:709) in a hosted flight.
 * autoWarpTo (TimeWarp.cs:748) is a coroutine: the host has to resume it after every physics step and after Update, or the warp starts and
 * never ends. Kerbal 1 in a circular 200 km orbit of Kerbin, a maneuver node 1500 s ahead:
 *   1. the warp speeds up to the rate getMaxWarpRateForTravel picks, slows down by itself and is over WARP_TO_MANNODE_MARGIN (60 s) before
 *      the burn starts; the "TimeWarpTo" lock is on while it runs (the button is disabled) and off afterwards;
 *   2. the stop key ends it at once: the rate falls to 1x and does not rise again, the lock goes;
 *   3. the slower key: the coroutine (WaitForFixedUpdate) takes one step down and ends the auto-warp, Update takes another in the same frame.
 *
 * WP-UE-04d, TimeWarp's screen messages (TimeWarp.cs:201-209, :709-816) as KSPCORE_EVENT_SCREEN_MESSAGE, with the ScreenMessage's duration
 * (d[0]), position (a) and object (b: 0 its own, 1 the rate / refusal line, 2 warpMessage, rewritten every step while warping):
 *   0. rails warp while flying at 50 km is refused once, with KSP's "not in the atmosphere" text (object 1, 3 s, upper centre);
 *   the warp of 1. posts its countdown (object 2, 5 s, lower centre) at most once a frame and ends with "complete"; 2. says "cancelled".
 *
 *   capi_warp_to <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft>
 */
#include "capi_followups_common.h"

#define KEY_COMMA 44
#define KEY_SLASH 47
#define MARGIN 60.0

static int32_t warp_index(void) { return snap()->frame.warp_index; }
static float warp_rate(void) { return snap()->frame.warp_rate; }

/* the events of one object since the last n_seen = 0 */
static int count_object(int32_t object, const char* text) {
    int i, n = 0;
    for (i = 0; i < n_seen; ++i)
        if (seen[i].kind == KSPCORE_EVENT_SCREEN_MESSAGE && seen[i].b == object && (text == NULL || strcmp(seen[i].text, text) == 0)) ++n;
    return n;
}

/* 0. a circular orbit at 50 km is inside Kerbin's atmosphere: TimeWarp.cs:462-464 */
static void refused_in_atmosphere(void) {
    kspcore_confignode* root = load_save("orbit");
    const char* text;
    int i;
    put_into_orbit(vessel_node(root, active()->id, NULL), 1, 650000.0, 0.0);
    store_save(root, "atmosphere");
    kspcore_confignode_release(root);
    fly("atmosphere", 0);
    frames(20);
    CHECK(active()->altitude > 40000.0 && active()->altitude < 60000.0 && warp_index() == 0);
    n_seen = 0;
    command(KSPCORE_CMD_TIME_WARP_INDEX, 4, 0, 0.0, 0.0, NULL);
    frames(10);
    text = kspcore_game_localize("#autoLOC_6001925", "1"); /* warpRates[maxPhysicsRate_index], index 0 = 1x */
    for (i = 0; i < n_seen; ++i)
        if (seen[i].kind == KSPCORE_EVENT_SCREEN_MESSAGE) printf("  message (object %d, style %d, %.1f s): %s\n", seen[i].b, seen[i].a, seen[i].duration, seen[i].text);
    CHECK(text[0] != '#' && warp_index() == 0 && warp_rate() == 1.0f);
    CHECK(count_object(1, text) == 1 && count_object(1, NULL) == 1);
    for (i = 0; i < n_seen; ++i)
        if (seen[i].kind == KSPCORE_EVENT_SCREEN_MESSAGE && seen[i].b == 1) CHECK(seen[i].a == 0 && seen[i].duration == 3.0);
}

/* a node `ahead` seconds from now with 100 m/s prograde; returns the UT the warp has to end at */
static double add_node(double ahead) {
    const kspcore_burn_view* bv;
    command(KSPCORE_CMD_MANEUVER_ADD, 0, 0, snap()->frame.ut + ahead, 0.0, NULL);
    command(KSPCORE_CMD_MANEUVER_SET_DV, 0, 2, 100.0, 0.0, NULL);
    frames(3);
    bv = kspcore_view_burn(sim);
    CHECK(bv->shown == 1 && bv->warp_to_enabled == 1 && bv->start_burn_in > ahead - 60.0);
    return snap()->frame.ut + bv->start_burn_in - MARGIN;
}

/* presses the button and lets the warp reach its highest rate */
static void start_warp(double target, int32_t top) {
    int i;
    CHECK(warp_index() == 0 && warp_rate() == 1.0f);
    command(KSPCORE_CMD_WARP_TO_MANEUVER, 0, 0, 0.0, 0.0, NULL);
    frames(2);
    CHECK(warp_index() >= 1);
    CHECK(kspcore_view_burn(sim)->warp_to_enabled == 0); /* InputLockManager.GetControlLock("TimeWarpTo") != None */
    for (i = 0; i < 200 && (warp_index() < top || warp_rate() < 100.0f); ++i) frames(1);
    printf("  after %d frames: index %d, rate %.1f, %.1f s before the target\n", i, warp_index(), warp_rate(), target - snap()->frame.ut);
    CHECK(warp_index() == top && warp_rate() == 100.0f);
}

int main(int argc, char** argv) {
    double target, ut;
    int i, slowing = 0;

    start_game(argc, argv, "warpto");
    make_orbit_save(argv[5]);
    fly("orbit", 0);
    frames(5);
    refused_in_atmosphere();
    fly("orbit", 0);
    frames(100);
    CHECK(active()->altitude > 190000.0 && warp_index() == 0);

    /* 1. to the node: about 1430 s of travel; 1000x would take under minTimeWarping (2.5 s), so 100x (index 4) */
    target = add_node(1500.0);
    printf("warp to UT %.2f, %.1f s ahead\n", target, target - snap()->frame.ut);
    n_seen = 0;
    start_warp(target, 4);
    for (i = 0; i < 2000 && (warp_index() != 0 || warp_rate() != 1.0f); ++i) {
        const int before = count_object(2, NULL);
        frames(1);
        CHECK(count_object(2, NULL) - before <= 1);
        if (n_seen > MAX_EVENTS / 2) n_seen = 0; /* the countdown is one line rewritten; keep the list from filling */
        if (warp_index() == 0 && warp_rate() > 1.0f) ++slowing;
    }
    ut = snap()->frame.ut;
    printf("over after %d frames, %d of them slowing down: UT %.2f, %.3f s from the target\n", i, slowing, ut, ut - target);
    CHECK(warp_index() == 0 && warp_rate() == 1.0f);
    CHECK(slowing >= 40 && slowing <= 60);      /* the rate falls over one second (getWarpAccel(.., 1.0)) */
    CHECK(fabs(ut - target) < 3.0 * 100 * 0.02); /* three physics steps at 100x */
    frames(5);
    CHECK(fabs(kspcore_view_burn(sim)->start_burn_in - MARGIN) < 7.0);
    CHECK(count_object(2, NULL) > 0 && has_message("#autoLOC_6001936")); /* "warp to" complete (TimeWarp.cs:808) */

    /* KSP refuses a new warp for the next physics steps in orbit: Vessel.GoOffRails (Vessel.cs:2466-2473) assigns `acceleration` 20 times
     * where it means to refill accelSmoothing, so the g-force averages in the gravity of the place where the last warp began, until 20 new
     * steps have replaced it */
    for (i = 0; i < 60 && (i < 20 || kspcore_view_flight(sim)->g_force > 0.1); ++i) frames(1);
    CHECK(i < 60);

    /* 2. the stop key */
    command(KSPCORE_CMD_MANEUVER_REMOVE, 0, 0, 0.0, 0.0, NULL);
    target = add_node(1500.0);
    n_seen = 0;
    start_warp(target, 4);
    CHECK(count_object(2, NULL) > 0);
    tap(KEY_SLASH);
    for (i = 0; i < 200; ++i) {
        frames(1);
        CHECK(warp_index() == 0);
    }
    printf("stopped: rate %.1f, %.1f s before the target\n", warp_rate(), target - snap()->frame.ut);
    CHECK(warp_rate() == 1.0f && target - snap()->frame.ut > 500.0);
    CHECK(has_message("#autoLOC_6001932")); /* "cancelled" (TimeWarp.cs:726) */
    CHECK(kspcore_view_burn(sim)->warp_to_enabled == 1);

    /* 3. the slower key: 100x -> 50x by the coroutine, -> 10x by Update; the warp goes on by hand and the button works again */
    start_warp(target, 4);
    tap(KEY_COMMA);
    frames(60);
    printf("slower: index %d, rate %.1f\n", warp_index(), warp_rate());
    CHECK(warp_index() == 2 && warp_rate() == 10.0f);
    CHECK(kspcore_view_burn(sim)->warp_to_enabled == 1);

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.warp_to: passed\n");
    return 0;
}
