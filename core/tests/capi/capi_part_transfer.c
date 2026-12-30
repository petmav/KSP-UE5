/*
 * WP-43b: resources and crew moved between the parts of a hosted ship (kspcore_part_transfer.h). The ship has equal fuel tanks, a cockpit with
 * one seat and two cabins with two.
 *
 * The expected amounts follow from UIPartActionResourceTransfer.cs:128: every update the target takes maxAmount / 20 per second of game time,
 * so t seconds after the click it holds maxAmount * t / 20 more; with n sources each gives 1 / n of that.
 *
 *   capi_part_transfer <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft>
 */
#include "capi_followups_common.h"
#include "kspcore/kspcore_eva.h"
#include "kspcore/kspcore_part_transfer.h"

#define NONE KSPCORE_RESOURCE_TRANSFER_NONE
#define OUT KSPCORE_RESOURCE_TRANSFER_OUT
#define IN KSPCORE_RESOURCE_TRANSFER_IN
#define KEY_ESCAPE 27

static int pause_presses(void) {
    kspcore_pause_menu m;
    memset(&m, 0, sizeof m);
    m.struct_size = sizeof m;
    CHECK(kspcore_game_pause_menu(sim, &m) == 1);
    return (int)m.pause_key_serial;
}

static uint32_t tanks[8], pod;
static int n_tanks;

static const kspcore_part_resource* resource(uint32_t part, const char* name) {
    static kspcore_part_resource rows[16];
    const size_t n = kspcore_part_resources(sim, part, rows, 16);
    size_t i;
    CHECK(n <= 16);
    for (i = 0; i < n; ++i)
        if (strcmp(rows[i].name, name) == 0) return &rows[i];
    return NULL;
}
static double amount(uint32_t part, const char* name) {
    const kspcore_part_resource* r = resource(part, name);
    CHECK(r != NULL);
    return r->amount;
}

/* the state of a row, -1: the window has no such row */
static int row(uint32_t part, const char* name) {
    kspcore_resource_transfer rows[16];
    const size_t n = kspcore_resource_transfers(sim, part, rows, 16);
    size_t i;
    CHECK(n <= 16);
    for (i = 0; i < n; ++i)
        if (strcmp(rows[i].name, name) == 0) {
            CHECK(rows[i].part_id == part);
            return rows[i].state;
        }
    return -1;
}

static void windows(int n, uint32_t a, uint32_t b, uint32_t c) {
    uint32_t ids[3];
    ids[0] = a;
    ids[1] = b;
    ids[2] = c;
    CHECK(kspcore_part_windows(sim, ids, (size_t)n) == 1);
}

static void press(uint32_t part, int direction, const char* name) {
    command(KSPCORE_CMD_RESOURCE_TRANSFER, (int32_t)part, direction, 0.0, 0.0, name);
    frames(1);
}

static int close_to(double a, double b, double tolerance) {
    if (fabs(a - b) <= tolerance) return 1;
    printf("%.6f is not %.6f\n", a, b);
    return 0;
}

static int crew_of(uint32_t part, const char** first) {
    static kspcore_eva_crew_member m[8];
    const size_t n = kspcore_eva_crew(sim, part, m, 8);
    if (first != NULL) *first = n > 0 ? m[0].name : "";
    return (int)n;
}

static int has(const uint32_t* list, size_t n, uint32_t id) {
    size_t i;
    for (i = 0; i < n; ++i)
        if (list[i] == id) return 1;
    return 0;
}

static kspcore_crew_transfer crew;
static int crewing(void) {
    memset(&crew, 0, sizeof crew);
    crew.struct_size = sizeof crew;
    return kspcore_crew_transfer_state(sim, &crew);
}

/* Escape goes down and up again: the release is what the game asks for (Input.GetKeyUp) */
static void escape(void) {
    static const int32_t key = KEY_ESCAPE;
    kspcore_input_frame in;
    frame_keys(&key, 1);
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.screen_width = 1280;
    in.screen_height = 720;
    in.has_focus = 1;
    real_time += 0.02f;
    in.real_time_since_startup = real_time;
    in.keys_up = &key;
    in.keys_up_count = 1;
    CHECK(kspcore_input_set_frame(sim, &in) == 1);
    CHECK(kspcore_frame(sim, 0.02) == 1);
    collect();
}

static int message_at(void) {
    int i;
    for (i = 0; i < n_seen; ++i)
        if (seen[i].kind == KSPCORE_EVENT_SCREEN_MESSAGE) return i;
    return -1;
}
static int count_messages(void) {
    int i, n = 0;
    for (i = 0; i < n_seen; ++i) n += seen[i].kind == KSPCORE_EVENT_SCREEN_MESSAGE;
    return n;
}

/* windows and buttons, with every tank full */
static void buttons(void) {
    const uint32_t a = tanks[0], b = tanks[1], c = tanks[2];
    const double full = resource(a, "LiquidFuel")->max_amount;

    /* only while two windows are open, and every open window has the resource */
    windows(1, a, 0, 0);
    frames(2);
    CHECK(row(a, "LiquidFuel") == -1);
    windows(2, a, pod, 0);
    frames(2);
    CHECK(row(a, "LiquidFuel") == -1);
    windows(2, a, b, 0);
    CHECK(row(a, "LiquidFuel") == NONE && row(b, "LiquidFuel") == NONE && row(a, "Oxidizer") == NONE);
    CHECK(kspcore_resource_transfers(sim, 0, NULL, 0) == 4);
    CHECK(row(c, "LiquidFuel") == -1);

    /* full: In finds no room and stops at once; the other's Out waits, as in KSP */
    CHECK(full > 0.0 && amount(a, "LiquidFuel") == full && amount(b, "LiquidFuel") == full);
    press(a, IN, "LiquidFuel");
    CHECK(row(a, "LiquidFuel") == NONE && row(b, "LiquidFuel") == OUT);
    CHECK(row(a, "Oxidizer") == NONE && row(b, "Oxidizer") == NONE);
    press(b, NONE, "LiquidFuel");
    CHECK(row(b, "LiquidFuel") == NONE && amount(a, "LiquidFuel") == full && amount(b, "LiquidFuel") == full);

    /* an unknown resource and a part without a window */
    press(a, IN, "Unobtainium");
    press(c, IN, "LiquidFuel");
    CHECK(row(a, "LiquidFuel") == NONE && row(b, "LiquidFuel") == NONE);
    windows(0, 0, 0, 0);
    CHECK(kspcore_resource_transfers(sim, 0, NULL, 0) == 0);
}

/* the tanks a and c have no liquid fuel (edited save) */
static void flow(void) {
    const uint32_t a = tanks[0], b = tanks[1], c = tanks[2];
    const double full = resource(a, "LiquidFuel")->max_amount, ox = amount(a, "Oxidizer");
    double t0, held, got_a, got_c;
    int i;
    CHECK(amount(a, "LiquidFuel") == 0.0 && amount(c, "LiquidFuel") == 0.0 && amount(b, "LiquidFuel") == full);

    /* one source: a twentieth of the target's maximum per second. The flow toggle of the tank does not matter (Part.cs:6605 asks flowMode only) */
    command(KSPCORE_CMD_PART_RESOURCE_FLOW, (int32_t)b, 0, 0.0, 0.0, "LiquidFuel");
    CHECK((resource(b, "LiquidFuel")->flags & KSPCORE_PART_RESOURCE_FLOW_ON) == 0);
    windows(2, a, b, 0);
    press(a, IN, "LiquidFuel");
    CHECK(row(a, "LiquidFuel") == IN && row(b, "LiquidFuel") == OUT);
    held = amount(a, "LiquidFuel");
    t0 = snap()->frame.ut;
    frames(100);
    CHECK(close_to(amount(a, "LiquidFuel") - held, full / 20.0 * (snap()->frame.ut - t0), full * 1e-9));
    CHECK(amount(a, "LiquidFuel") > full * 0.09);
    CHECK(close_to(amount(a, "LiquidFuel") + amount(b, "LiquidFuel"), full, full * 1e-12));
    CHECK(amount(a, "Oxidizer") == ox);

    /* the stop button of the other window stops both */
    press(b, NONE, "LiquidFuel");
    CHECK(row(a, "LiquidFuel") == NONE && row(b, "LiquidFuel") == NONE);
    held = amount(a, "LiquidFuel");
    frames(20);
    CHECK(amount(a, "LiquidFuel") == held);

    /* paused: nothing moves, and the time that passed on the clock is not made up for */
    press(a, IN, "LiquidFuel");
    command(KSPCORE_CMD_PAUSE, 1, 0, 0.0, 0.0, NULL);
    held = amount(a, "LiquidFuel");
    frames(50);
    CHECK(amount(a, "LiquidFuel") == held);
    command(KSPCORE_CMD_PAUSE, 0, 0, 0.0, 0.0, NULL);
    frames(2);
    CHECK(amount(a, "LiquidFuel") > held && amount(a, "LiquidFuel") - held < full / 20.0 * 0.1);

    /* the map hides the windows: the target stops, the source's Out stays, and no button can be pressed (UpdateItem, :101-125) */
    CHECK(row(a, "LiquidFuel") == IN);
    command(KSPCORE_CMD_MAP_VIEW, 1, 0, 0.0, 0.0, NULL);
    frames(2);
    held = amount(a, "LiquidFuel");
    CHECK(row(a, "LiquidFuel") == NONE && row(b, "LiquidFuel") == OUT);
    press(a, IN, "LiquidFuel");
    frames(20);
    CHECK(row(a, "LiquidFuel") == NONE && amount(a, "LiquidFuel") == held);
    command(KSPCORE_CMD_MAP_VIEW, 0, 0, 0.0, 0.0, NULL);
    frames(20);
    CHECK(row(a, "LiquidFuel") == NONE && row(b, "LiquidFuel") == OUT && amount(a, "LiquidFuel") == held);
    press(a, IN, "LiquidFuel");
    frames(1);
    CHECK(row(a, "LiquidFuel") == IN && amount(a, "LiquidFuel") > held);

    /* a third window: its tank only joins with a click of its own; then b fills both */
    windows(3, a, b, c);
    frames(5);
    CHECK(row(a, "LiquidFuel") == IN && row(b, "LiquidFuel") == OUT && row(c, "LiquidFuel") == NONE);
    CHECK(amount(c, "LiquidFuel") == 0.0);
    press(a, NONE, "LiquidFuel");
    press(b, OUT, "LiquidFuel");
    CHECK(row(a, "LiquidFuel") == IN && row(b, "LiquidFuel") == OUT && row(c, "LiquidFuel") == IN);
    got_a = amount(a, "LiquidFuel");
    got_c = amount(c, "LiquidFuel");
    t0 = snap()->frame.ut;
    frames(50);
    /* shared by the two that have room (OnBtnOut, :211-218) */
    CHECK(close_to(amount(a, "LiquidFuel") - got_a, full / 40.0 * (snap()->frame.ut - t0), full * 1e-9));
    CHECK(close_to(amount(c, "LiquidFuel") - got_c, full / 40.0 * (snap()->frame.ut - t0), full * 1e-9));

    /* closing the source's window stops the targets */
    windows(2, a, c, 0);
    frames(1);
    held = amount(a, "LiquidFuel");
    got_c = amount(c, "LiquidFuel");
    frames(20);
    CHECK(row(a, "LiquidFuel") == IN && row(c, "LiquidFuel") == IN); /* each sees the other still at work (UpdateItem, :105) */
    CHECK(amount(a, "LiquidFuel") == held && amount(c, "LiquidFuel") == got_c);
    press(a, NONE, "LiquidFuel");
    CHECK(row(a, "LiquidFuel") == NONE && row(c, "LiquidFuel") == NONE);

    /* until the source is empty: both rows end */
    windows(2, a, c, 0);
    press(a, IN, "LiquidFuel");
    for (i = 0; i < 3000 && row(a, "LiquidFuel") == IN; ++i) frames(1);
    CHECK(row(a, "LiquidFuel") == NONE && row(c, "LiquidFuel") == NONE);
    CHECK(amount(c, "LiquidFuel") == 0.0);
    CHECK(close_to(amount(a, "LiquidFuel") + amount(b, "LiquidFuel"), full, full * 1e-12));
    windows(0, 0, 0, 0);
}

static void move_crew(void) {
    const char* first = NULL;
    char name[128], text[512];
    uint32_t cabin;
    int k, seated = crew_of(pod, &first);
    CHECK(seated >= 1);
    snprintf(name, sizeof name, "%s", first);
    CHECK(crewing() == 0);

    /* nobody of that name */
    command(KSPCORE_CMD_CREW_TRANSFER_START, (int32_t)pod, 0, 0.0, 0.0, "Nobody Kerman");
    CHECK(crewing() == 0);

    command(KSPCORE_CMD_CREW_TRANSFER_START, (int32_t)pod, 0, 0.0, 0.0, name);
    CHECK(crewing() == 1);
    printf("%s, %d parts free, %d full\n", crew.instruction, (int)crew.free_count, (int)crew.full_count);
    CHECK(crew.part_id == pod && strcmp(crew.crew_name, name) == 0 && strstr(crew.instruction, name) != NULL);
    CHECK(crew.free_count == 2 && !has(crew.free_parts, crew.free_count, pod) && !has(crew.free_parts, crew.free_count, tanks[0]));
    cabin = crew.free_parts[0];

    /* everything but the camera is locked: Space does not stage */
    k = (int)active()->part_count;
    tap(KEY_SPACE);
    frames(20);
    CHECK((int)active()->part_count == k);

    /* the kerbal's own part answers, a tank does not; the transfer goes on */
    n_seen = 0;
    command(KSPCORE_CMD_CREW_TRANSFER_PICK, (int32_t)pod, 0, 0.0, 0.0, NULL);
    CHECK(has_message("#autoLOC_135891"));
    n_seen = 0;
    command(KSPCORE_CMD_CREW_TRANSFER_PICK, (int32_t)tanks[0], 0, 0.0, 0.0, NULL);
    CHECK(count_messages() == 0 && crewing() == 1);

    /* Escape: over, and the pause menu stays closed */
    k = pause_presses();
    escape();
    CHECK(crewing() == 0 && pause_presses() == k);
    escape();
    CHECK(pause_presses() == k + 1);
    CHECK(crew_of(pod, NULL) == seated);

    /* and the move itself */
    command(KSPCORE_CMD_CREW_TRANSFER_START, (int32_t)pod, 0, 0.0, 0.0, name);
    CHECK(crewing() == 1);
    n_seen = 0;
    command(KSPCORE_CMD_CREW_TRANSFER_PICK, (int32_t)cabin, 0, 0.0, 0.0, NULL);
    frames(3);
    CHECK(crewing() == 0);
    CHECK(crew_of(pod, NULL) == seated - 1 && crew_of(cabin, &first) == 1 && strcmp(first, name) == 0);
    CHECK(count_messages() == 1);
    snprintf(text, sizeof text, "%s", seen[message_at()].text);
    printf("%s\n", text);
    CHECK(strstr(text, name) != NULL);

    /* back again: the lock is gone and the way is free */
    command(KSPCORE_CMD_CREW_TRANSFER_START, (int32_t)cabin, 0, 0.0, 0.0, name);
    CHECK(crewing() == 1 && has(crew.free_parts, crew.free_count, pod));
    command(KSPCORE_CMD_CREW_TRANSFER_PICK, (int32_t)pod, 0, 0.0, 0.0, NULL);
    frames(3);
    CHECK(crewing() == 0 && crew_of(pod, NULL) == seated && crew_of(cabin, NULL) == 0);

    command(KSPCORE_CMD_CREW_TRANSFER_START, (int32_t)pod, 0, 0.0, 0.0, name);
    CHECK(crewing() == 1);
    command(KSPCORE_CMD_CREW_TRANSFER_CANCEL, 0, 0, 0.0, 0.0, NULL);
    CHECK(crewing() == 0);
}

int main(int argc, char** argv) {
    uint32_t i, first, count;
    double largest = 0.0;
    kspcore_confignode *root, *ship;
    int k, r, at = 0;

    start_game(argc, argv, "transfer43");
    CHECK(kspcore_part_windows(sim, NULL, 0) == 0); /* no flight scene */
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    enter_flight();
    frames(100);

    first = active()->first_part;
    count = active()->part_count;
    for (i = first; i < first + count; ++i) {
        const kspcore_part_resource* f = resource(snap()->parts[i].id, "LiquidFuel");
        if (f != NULL && f->max_amount > largest) largest = f->max_amount;
    }
    for (i = first; i < first + count; ++i) {
        const uint32_t id = snap()->parts[i].id;
        const kspcore_part_resource* f = resource(id, "LiquidFuel");
        if (f != NULL && f->max_amount == largest && n_tanks < 8) tanks[n_tanks++] = id;
        if (pod == 0 && crew_of(id, NULL) > 0) pod = id;
    }
    printf("%d parts, %d tanks of %g units, the crewed part %u\n", (int)count, n_tanks, largest, pod);
    CHECK(n_tanks >= 3 && pod != 0);

    buttons();
    move_crew();

    /* the same ship with two tanks without liquid fuel */
    save("full");
    root = load_save("full");
    ship = vessel_node(root, active()->id, &at);
    for (k = 0; k < kspcore_confignode_node_count(ship); ++k) {
        kspcore_confignode* part = kspcore_confignode_child_at(ship, k);
        const char* uid = kspcore_confignode_get_value(part, "uid", 0);
        if (strcmp(kspcore_confignode_name(part), "PART") != 0 || uid == NULL) continue;
        if (strtoul(uid, NULL, 10) != tanks[0] && strtoul(uid, NULL, 10) != tanks[2]) continue;
        for (r = 0; kspcore_confignode_get_node(part, "RESOURCE", r) != NULL; ++r) {
            kspcore_confignode* res = kspcore_confignode_get_node(part, "RESOURCE", r);
            if (strcmp(text_of(res, "name"), "LiquidFuel") == 0) set_value(res, "amount", "0");
        }
    }
    store_save(root, "low");
    kspcore_confignode_release(root);
    fly("low", at);
    frames(100);
    flow();

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi.part_transfer ok\n");
    return 0;
}
