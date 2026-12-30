/*
 * WP-33b: inventories, ground parts and the construction panel in the hosted game, through the C ABI alone (kspcore_inventory.h).
 *
 *   capi_inventory game_root data_dir reduced_model_dir saves_dir craft extraction_root out_file
 *
 * The program drives a script and writes what the library answers into out_file, one record a line; tools/wp33b/check_inventory.py
 * computes the same records from the part configs, the craft and the C# rules (without the port) and compares them. The pod's colliders
 * and the kerbals' prefabs are the SYNTHETIC ones of tests/data/wp32b; no checked value depends on them.
 *
 *   VAB     Kerbal X: what the pod and the three seats hold; cargo parts put in, stacked, split, refused over the limits; save the craft
 *   pad     the launched craft holds the same; moves between pod and seats; quicksave / quickload keeps them
 *   EVA     a kerbal takes a part out of the pod and boards with it; another climbs down, is out of reach of the pod, opens the
 *           construction panel, puts the ground lamp down as its own vessel and retrieves it
 */
#include "capi_followups_common.h"
#include "kspcore/kspcore_editor.h"
#include "kspcore/kspcore_eva.h"
#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_inventory.h"

#define KEY_S 115
#define KEY_A 97

static FILE* out;
static char pod_name[64];

/* ---- records ---------------------------------------------------------------------------------------------------------------- */

static uint32_t containers(kspcore_inventory_container* c, size_t cap) {
    const size_t n = kspcore_inventory_containers(sim, c, cap);
    CHECK(n <= cap);
    return (uint32_t)n;
}

static void dump_slots(const char* tag, uint32_t part, const char* kerbal) {
    kspcore_inventory_slot s[32];
    const size_t n = kspcore_inventory_slots(sim, part, kerbal, s, 32);
    size_t i;
    CHECK(n > 0 && n <= 32);
    for (i = 0; i < n; ++i)
        if (s[i].part_name[0] != '\0')
            fprintf(out, "slot\t%s\t%s\t%d\t%s\t%d\t%d\t%.9g\t%.9g\t%u\n", tag, kerbal, s[i].slot, s[i].part_name, s[i].quantity, s[i].stack_capacity, s[i].part_mass,
                    s[i].packed_volume, s[i].deployable);
    /* a stored part's model id is the snapshot's: its name comes back */
    for (i = 0; i < n; ++i)
        if (s[i].part_name[0] != '\0') CHECK(strcmp(kspcore_game_model_name(kspcore_game_model_id(s[i].part_name)), s[i].part_name) == 0);
}

static void dump(const char* tag) {
    kspcore_inventory_container c[16];
    char names[16][64];
    uint32_t parts[16], flags[16];
    const uint32_t n = containers(c, 16);
    uint32_t i;
    for (i = 0; i < n; ++i) {
        parts[i] = c[i].part_id;
        flags[i] = c[i].flags;
        snprintf(names[i], sizeof names[i], "%s", c[i].kerbal);
        fprintf(out, "container\t%s\t%s\t%s\t%d\t%d\t%.9g\t%.9g\t%.9g\t%.9g\t%u\n", tag, c[i].kerbal, c[i].part_name, c[i].slots, c[i].free_slots, c[i].volume_occupied,
                c[i].volume_limit, c[i].mass_occupied, c[i].mass_limit, c[i].flags & (KSPCORE_INVENTORY_KERBAL | KSPCORE_INVENTORY_IN_REACH));
    }
    for (i = 0; i < n; ++i) dump_slots(tag, parts[i], names[i]);
    (void)flags;
}

static void held_(const char* tag) {
    kspcore_inventory_held h;
    memset(&h, 0, sizeof h);
    h.struct_size = sizeof h;
    if (kspcore_inventory_get_held(sim, &h) == 1)
        fprintf(out, "held\t%s\t%s\t%d\t%.9g\t%.9g\n", tag, h.part_name, h.quantity, h.part_mass, h.packed_volume);
    else
        fprintf(out, "held\t%s\t-\t0\t0\t0\n", tag);
}

/* the result of a call, and why it refused */
static void record(const char* tag, int result) {
    fprintf(out, "call\t%s\t%d\t%d\n", tag, result, result > 0 ? 0 : kspcore_inventory_reason(sim));
}

static void preview(const char* tag, uint32_t part, const char* kerbal, int slot, uint32_t flags) {
    kspcore_inventory_preview p;
    memset(&p, 0, sizeof p);
    p.struct_size = sizeof p;
    CHECK(kspcore_inventory_get_preview(sim, part, kerbal, slot, flags, &p) == 1);
    fprintf(out, "preview\t%s\t%.9g\t%.9g\t%u\t%u\n", tag, p.volume, p.mass, p.volume_over, p.mass_over);
}

static uint32_t part_named(const char* name) {
    kspcore_inventory_container c[16];
    const uint32_t n = containers(c, 16);
    uint32_t i;
    for (i = 0; i < n; ++i)
        if (strcmp(c[i].part_name, name) == 0 && c[i].kerbal[0] == '\0') return c[i].part_id;
    return 0;
}

/* take slot `from` and click slot `to`; whatever stays on the cursor goes back */
static int move(const char* tag, uint32_t part, const char* kerbal, int from, uint32_t to_part, const char* to_kerbal, int to, uint32_t pick_flags, uint32_t put_flags) {
    int r;
    CHECK(kspcore_inventory_pick(sim, part, kerbal, from, pick_flags) == 1);
    r = kspcore_inventory_put(sim, to_part, to_kerbal, to, put_flags);
    record(tag, r);
    CHECK(r >= 0);
    if (r != 1) CHECK(kspcore_inventory_return(sim) == 1);
    return r;
}

static void add(const char* tag, const char* name, uint32_t part, const char* kerbal, int slot, uint32_t flags) {
    int r;
    CHECK(kspcore_inventory_hold_new(sim, name) == 1);
    preview(tag, part, kerbal, slot, flags);
    r = kspcore_inventory_put(sim, part, kerbal, slot, flags);
    record(tag, r);
    CHECK(r >= 0);
    if (r != 1) CHECK(kspcore_inventory_discard(sim) == 1);
}

/* ---- the scenes -------------------------------------------------------------------------------------------------------------- */

static void vab(const char* craft, char* saved, size_t saved_size, char name[4][64]) {
    kspcore_inventory_container c[16];
    uint32_t n, i, pod;
    int k = 0;
    CHECK(kspcore_editor_open(sim, KSPCORE_FACILITY_VAB, KSPCORE_EDITOR_START_BUILDING, NULL) == 1);
    for (i = 0; i < 5 && requested_scene() < 0; ++i) frames(1);
    CHECK(requested_scene() == KSPCORE_SCENE_EDITOR);
    n_seen = 0;
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_EDITOR) == 1);
    frames(5);
    CHECK(kspcore_editor_load_craft(sim, craft, 0) == 1);
    frames(10);
    pod = part_named(pod_name);
    CHECK(pod != 0);
    n = containers(c, 16);
    for (i = 0; i < n; ++i)
        if (c[i].kerbal[0] != '\0') snprintf(name[k++], 64, "%s", c[i].kerbal);
    CHECK(k == 3);
    dump("vab-start");

    /* refusals and limits */
    CHECK(kspcore_inventory_pick(sim, pod, "", 0, 0) == 0);
    fprintf(out, "call\tpick-empty\t0\t%d\n", kspcore_inventory_reason(sim));
    CHECK(kspcore_inventory_pick(sim, pod, "", 9, 0) == 0);
    fprintf(out, "call\tpick-no-slot\t0\t%d\n", kspcore_inventory_reason(sim));
    record("put-nothing", kspcore_inventory_put(sim, pod, "", 0, 0));
    record("hold-tank", kspcore_inventory_hold_new(sim, "fuelTankSmall")); /* a construction part: packedVolume -1 */
    record("put-tank", kspcore_inventory_put(sim, pod, "", 0, 0));
    CHECK(kspcore_inventory_discard(sim) == 1);

    add("lamp", "groundLight1", pod, "", 0, 0);
    add("kits", "evaRepairKit", pod, "", 1, 0);
    add("kit-2", "evaRepairKit", pod, "", 1, 0);          /* stacks */
    add("kit-fill", "evaRepairKit", pod, "", 1, 1);       /* the modifier: the stack is filled */
    add("anchor", "groundAnchor", pod, "", 2, 0);
    add("kit-kerbal", "evaRepairKit", pod, name[0], 0, 0); /* a different part in the slot: swap */
    dump("vab-filled");

    /* split a stack, stack it again, move the whole stack */
    CHECK(kspcore_inventory_pick(sim, pod, "", 2, 0) == 1);
    CHECK(kspcore_inventory_discard(sim) == 1); /* the anchor goes */
    move("split", pod, "", 1, pod, "", 2, 0, 0);
    dump_slots("split", pod, "");
    move("unsplit", pod, "", 2, pod, "", 1, 0, 0);
    dump_slots("unsplit", pod, "");
    move("stack-whole", pod, "", 1, pod, "", 2, 1, 0);
    dump_slots("stack-whole", pod, "");
    add("kit-full", "evaRepairKit", pod, "", 2, 0); /* a full stack: the click swaps */
    add("kit-again", "evaRepairKit", pod, "", 2, 0);
    dump_slots("refill", pod, "");

    /* a kerbal's limits: 2 slots, 40 L, 65 kg */
    add("kerbal-volume", "groundAnchor", pod, name[2], 0, 0);
    add("kerbal-lamps", "groundLight1", pod, name[2], 1, 1);
    dump_slots("kerbal-lamps", pod, name[2]);
    move("chute-out", pod, name[1], 0, pod, "", 1, 0, 0);
    move("lamp-volume", pod, "", 0, pod, name[1], 0, 0, 0);
    add("lamp-2", "groundLight1", pod, "", 0, 0); /* for the flight: a lamp to put down */
    dump("vab-end");

    CHECK(kspcore_inventory_pick(sim, pod, "", 1, 0) == 1);
    CHECK(kspcore_inventory_return(sim) == 1);
    CHECK(kspcore_editor_save(sim, 1) == 1);
    snprintf(saved, saved_size, "%s", kspcore_editor_saved_path(sim));
    CHECK(kspcore_editor_load_craft(sim, saved, 0) == 1); /* the craft file holds what the pod holds */
    frames(10);
    dump("vab-reloaded");
}

/* the editor's launch button, as KSP's: it saves the game first; the craft in the editor is the one launched */
static void pad(void) {
    int i;
    n_seen = 0;
    CHECK(kspcore_editor_launch(sim, "LaunchPad") != 0);
    for (i = 0; i < 20 && requested_scene() < 0; ++i) {
        kspcore_editor_check c;
        memset(&c, 0, sizeof c);
        c.struct_size = sizeof c;
        if (kspcore_editor_check_get(sim, &c) == 1) CHECK(kspcore_editor_check_answer(sim, 1) == 1);
        frames(1);
    }
    enter_flight();
    frames(60);
    dump("pad-start");
}

static kspcore_eva_state eva;
static void look(uint32_t kerbal) {
    memset(&eva, 0, sizeof eva);
    eva.struct_size = sizeof eva;
    CHECK(kspcore_eva_get_state(sim, kerbal, &eva) == 1);
}

static uint32_t leave(uint32_t pod, const char* who) {
    kspcore_eva_crew_member m[8];
    const size_t n = kspcore_eva_crew(sim, pod, m, 8);
    size_t i;
    uint32_t kerbal = 0;
    for (i = 0; i < n; ++i)
        if (strcmp(m[i].name, who) == 0) break;
    CHECK(i < n);
    kerbal = kspcore_eva_start(sim, pod, (int)i, KSPCORE_EVA_ANY_HATCH);
    CHECK(kerbal != 0);
    for (i = 0; i < 300; ++i) {
        frames(1);
        if (snap()->frame.active_vessel_id == (int32_t)kerbal && kspcore_eva_get_state(sim, kerbal, &eva) == 1) break;
    }
    CHECK(snap()->frame.active_vessel_id == (int32_t)kerbal);
    frames(150);
    look(kerbal);
    return kerbal;
}

static uint32_t kerbal_container(const char* who_title) {
    kspcore_inventory_container c[16];
    const uint32_t n = containers(c, 16);
    uint32_t i;
    for (i = 0; i < n; ++i)
        if ((c[i].flags & KSPCORE_INVENTORY_KERBAL) != 0 && c[i].kerbal[0] == '\0' && strcmp(c[i].title, who_title) == 0) return c[i].part_id;
    for (i = 0; i < n; ++i)
        if ((c[i].flags & KSPCORE_INVENTORY_KERBAL) != 0 && c[i].kerbal[0] == '\0') return c[i].part_id;
    return 0;
}

static void boarding(uint32_t pod, char name[4][64]) {
    uint32_t kerbal = leave(pod, name[2]), part;
    pod = part_named(pod_name);
    part = kerbal_container("");
    CHECK(part != 0);
    dump("eva-hatch");
    /* at the hatch the pod is within reach: the kerbal takes a repair kit and boards with it */
    move("eva-take", pod, "", 2, part, "", 1, 1, 0);
    dump("eva-took");
    CHECK(kspcore_eva_board(sim, kerbal) == 1);
    for (kerbal = 0; kerbal < 200; ++kerbal) frames(1);
    dump("boarded");
}

static void until(const char* state, int key, uint32_t kerbal, int limit) {
    int i;
    for (i = 0; i < limit && strcmp(eva.fsm_state, state) != 0; ++i) {
        int32_t k = key;
        frame_keys(key != 0 ? &k : NULL, key != 0 ? 1 : 0);
        look(kerbal);
    }
    if (strcmp(eva.fsm_state, state) != 0) printf("kerbal in %s, wanted %s\n", eva.fsm_state, state);
    CHECK(strcmp(eva.fsm_state, state) == 0);
}

static float pod_distance(void) {
    kspcore_inventory_container c[16];
    const uint32_t n = containers(c, 16);
    uint32_t i;
    for (i = 0; i < n; ++i)
        if (strcmp(c[i].part_name, pod_name) == 0 && c[i].kerbal[0] == '\0') return c[i].distance;
    return -1.0f;
}

static int vessel_count(void) { return (int)snap()->vessel_count; }

static void ground(char name[4][64]) {
    uint32_t pod = part_named(pod_name), kerbal, part, i;
    kspcore_inventory_placement p;
    kspcore_construction_state s;
    int before, frames_left, slot = -1;
    double start[3];
    int32_t a = KEY_A;

    /* the lamp goes to the first kerbal's seat (moved in the VAB to the second's) */
    kerbal = leave(pod, name[1]);
    until("Ladder (Idle)", 0, kerbal, 100);
    until("Ladder (End Reached)", KEY_S, kerbal, 3000); /* down the pod's ladder, then let go (as capi_eva does) */
    tap(32);
    until("Idle (Grounded)", 0, kerbal, 600);
    printf("down: %.3f m from the pod, %s\n", pod_distance(), eva.fsm_state);
    /* away from the rocket, which the lamp's downward ray would hit: walk on until the ghost has ground under it */
    {
        static const int32_t ways[8] = {119, 119, 119, 119, 119, 119, 119, 119}; /* W: farther each try */
        int w, f, ok = 0;
        for (w = 0; w < 8 && !ok; ++w) {
            kspcore_inventory_slot ks[4];
            kspcore_inventory_placement q;
            int lamp_slot = -1;
            size_t n, k;
            uint32_t self;
            for (f = 0; f < 300; ++f) {
                int32_t key = ways[w];
                frame_keys(&key, 1);
            }
            look(kerbal);
            until("Idle (Grounded)", 0, kerbal, 600);
            frames(50);
            self = kerbal_container("");
            n = kspcore_inventory_slots(sim, self, "", ks, 4);
            for (k = 0; k < n && k < 4; ++k)
                if (ks[k].deployable == 1) lamp_slot = (int)k;
            CHECK(lamp_slot >= 0);
            CHECK(kspcore_inventory_place(sim, self, lamp_slot) == 1);
            memset(&q, 0, sizeof q);
            q.struct_size = sizeof q;
            for (f = 0; f < 100; ++f) {
                frames(1);
                if (kspcore_inventory_get_placement(sim, &q) == 1 && q.ready) break;
            }
            ok = q.ready && q.ok;
            printf("way %d: %.3f m from the pod, ground %u, within the cap %u\n", w, pod_distance(), q.on_terrain, q.inside_cap);
            CHECK(kspcore_inventory_place_cancel(sim) == 1);
            frames(100);
        }
        CHECK(ok);
    }
    look(kerbal);
    part = kerbal_container("");
    CHECK(part != 0);
    dump("grounded");
    pod = part_named(pod_name);
    record("far-pick", kspcore_inventory_pick(sim, pod, "", 1, 0));

    /* the construction panel: the weight limit of one kerbal on Kerbin */
    CHECK(kspcore_construction_open(sim, 1) == 1);
    frames(2);
    memset(&s, 0, sizeof s);
    s.struct_size = sizeof s;
    CHECK(kspcore_construction_get_state(sim, &s) == 1);
    fprintf(out, "construction\t%u\t%d\t%d\t%.17g\t%.17g\t%.17g\n", s.open, s.mode, s.assisting_kerbals, s.weight_limit, s.gravity, s.mass_limit);
    CHECK(kspcore_construction_open(sim, 0) == 1);
    frames(2);
    CHECK(kspcore_construction_get_state(sim, &s) == 1);
    CHECK(s.open == 0);

    {
        kspcore_inventory_slot ks[4];
        const size_t n = kspcore_inventory_slots(sim, part, "", ks, 4);
        for (i = 0; i < n; ++i)
            if (ks[i].deployable == 1) slot = (int)i;
    }
    CHECK(slot >= 0);
    record("place-chute", kspcore_inventory_place(sim, part, 1 - slot));
    before = vessel_count();
    record("place", kspcore_inventory_place(sim, part, slot));
    memset(&p, 0, sizeof p);
    p.struct_size = sizeof p;
    for (frames_left = 100; frames_left > 0; --frames_left) {
        frames(1);
        if (kspcore_inventory_get_placement(sim, &p) == 1 && p.ready) break;
    }
    CHECK(frames_left > 0);
    fprintf(out, "placement\t%s\t%u\t%u\t%u\n", p.part_name, p.ok, p.on_terrain, p.inside_cap);
    memcpy(start, p.position, sizeof start);
    {
        /* TRANSLATE_LEFT turns it (ModuleInventoryPart.cs:1346): J; A is the second key of that binding, for the docking mode only (GameSettings.cs:1267) */
        const int32_t j = 106;
        float r0[4];
        double dot;
        memcpy(r0, p.rotation, sizeof r0);
        for (i = 0; i < 50; ++i) frame_keys(&a, 1);
        CHECK(kspcore_inventory_get_placement(sim, &p) == 1);
        dot = fabs(r0[0] * p.rotation[0] + r0[1] * p.rotation[1] + r0[2] * p.rotation[2] + r0[3] * p.rotation[3]);
        CHECK(dot > 0.99999);
        for (i = 0; i < 50; ++i) frame_keys(&j, 1);
        CHECK(kspcore_inventory_get_placement(sim, &p) == 1);
        dot = fabs(r0[0] * p.rotation[0] + r0[1] * p.rotation[1] + r0[2] * p.rotation[2] + r0[3] * p.rotation[3]);
        printf("turned %.3f degrees\n", 2.0 * acos(dot > 1.0 ? 1.0 : dot) * 180.0 / 3.14159265358979);
        fprintf(out, "turned\t%d\n", 2.0 * acos(dot > 1.0 ? 1.0 : dot) * 180.0 / 3.14159265358979 > 10.0);
    }
    CHECK(kspcore_inventory_place_confirm(sim) == 1);
    frames(10);
    CHECK(kspcore_inventory_get_placement(sim, &p) == 0);
    fprintf(out, "vessels\tplaced\t%d\n", vessel_count() - before);
    for (i = 0; i < 300; ++i) frames(1);
    dump_slots("after-place", part, "");

    {
        uint32_t lamp = 0, j;
        for (j = 0; j < snap()->part_count; ++j) {
            const char* title = kspcore_part_title(sim, snap()->parts[j].id);
            if (title != NULL && strcmp(title, kspcore_game_localize("#autoLOC_6011158", NULL)) == 0) lamp = snap()->parts[j].id;
        }
        CHECK(lamp != 0);
        CHECK(kspcore_game_quicksave(sim) == 1);
        {
            kspcore_part_window_item items[64];
            const size_t n = kspcore_part_window(sim, lamp, items, 64);
            size_t k;
            int found = 0;
            for (k = 0; k < n && k < 64; ++k)
                if (items[k].kind == KSPCORE_PART_ITEM_EVENT && strcmp(items[k].name, "RetrievePart") == 0) {
                    found = 1;
                    command(KSPCORE_CMD_PART_EVENT, (int)lamp, items[k].module_index + 1, 0.0, 0.0, "RetrievePart");
                    break;
                }
            fprintf(out, "retrieve-button\t%d\n", found);
        }
        for (i = 0; i < 300; ++i) frames(1);
        fprintf(out, "vessels\tretrieved\t%d\n", vessel_count() - before);
        dump_slots("retrieved", part, "");
    }
}

int main(int argc, char** argv) {
    char saved[1200], name[4][64];
    if (argc < 8) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir craft extraction_root out_file\n", argv[0]);
        return 2;
    }
    extraction_root = argv[6];
    out = fopen(argv[7], "w");
    CHECK(out != NULL);
    setvbuf(out, NULL, _IONBF, 0);
    snprintf(pod_name, sizeof pod_name, "mk1-3pod");
    start_game(argc, argv, "wp33b");
    vab(argv[5], saved, sizeof saved, name);
    pad();
    {
        const uint32_t pod = part_named(pod_name);
        CHECK(pod != 0);
        move("pad-kit", pod, "", 2, pod, name[0], 1, 1, 0); /* the whole stack: the swapped jetpack goes back */
        move("pad-kit-back", pod, name[0], 1, pod, "", 2, 1, 0);
        CHECK(kspcore_inventory_pick(sim, pod, "", 1, 0) == 1);
        CHECK(kspcore_game_quicksave(sim) == 1); /* the part on the cursor goes back first */
        held_("after-quicksave");
        dump("pad-saved");
        CHECK(kspcore_game_quickload(sim) == 1);
        frames(2);
        enter_flight();
        frames(60);
        dump("pad-loaded");
        /* the second kerbal takes the lamp; its parachute comes back to the pod */
        move("bill-lamp", part_named(pod_name), "", 0, part_named(pod_name), name[1], 0, 0, 0);
        dump("bill-lamp");
        /* and a parachute for its jetpack: with a jetpack stored a kerbal cannot take a part back (ModuleInventoryPart.cs:1584) */
        move("bill-chute", part_named(pod_name), "", 1, part_named(pod_name), name[1], 1, 0, 0);
        dump("bill-chute");
    }
    boarding(part_named(pod_name), name);
    ground(name);
    fclose(out);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_inventory: done\n");
    return 0;
}
