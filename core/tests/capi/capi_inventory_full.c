/*
 * WP-33c: what WP-33b left open, through the C ABI alone.
 *
 *   capi_inventory_full game_root data_dir reduced_model_dir saves_dir craft extraction_root out_file
 *
 * tools/wp33c/check_full.py states what every record must be, from the rules of core/STATUS.md "WP-33c" and without the port.
 *
 *   VAB     a held part goes back with every slot of the pod taken (after one swap, after two, when its kerbal has left the seat),
 *           and an editor save made with a part on the cursor keeps it
 *   repairs (a run of its own per kerbal, `repairing_kerbal`) the repair buttons of a broken leg and a cut parachute: a pilot is refused, an engineer
 *           without kits repairs the parachute only, with kits the leg too
 *   EVA     a ground part cannot be put where another one stands
 */
#include "capi_followups_common.h"
#include "kspcore/kspcore_editor.h"
#include "kspcore/kspcore_eva.h"
#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_inventory.h"

#define KEY_S 115

static FILE* out;
static char pod_name[64];

static uint32_t containers(kspcore_inventory_container* c, size_t cap) {
    const size_t n = kspcore_inventory_containers(sim, c, cap);
    CHECK(n <= cap);
    return (uint32_t)n;
}

static void held_(const char* tag) {
    kspcore_inventory_held h;
    memset(&h, 0, sizeof h);
    h.struct_size = sizeof h;
    fprintf(out, "held\t%s\t%s\n", tag, kspcore_inventory_get_held(sim, &h) == 1 ? h.part_name : "-");
}

/* the result of a call, and why it refused */
static void record(const char* tag, int result) {
    fprintf(out, "call\t%s\t%d\t%d\n", tag, result, result > 0 ? 0 : kspcore_inventory_reason(sim));
}

static uint32_t part_named(const char* name) {
    kspcore_inventory_container c[16];
    const uint32_t n = containers(c, 16);
    uint32_t i;
    for (i = 0; i < n; ++i)
        if (strcmp(c[i].part_name, name) == 0 && c[i].kerbal[0] == '\0') return c[i].part_id;
    return 0;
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

static int vessel_count(void) { return (int)snap()->vessel_count; }

static void slots_of(const char* tag, uint32_t part, const char* kerbal) {
    kspcore_inventory_slot s[8];
    const size_t n = kspcore_inventory_slots(sim, part, kerbal, s, 8);
    size_t i;
    CHECK(n > 0 && n <= 8);
    for (i = 0; i < n; ++i)
        fprintf(out, "slot\t%s\t%d\t%s\t%d\n", tag, s[i].slot, s[i].part_name[0] != '\0' ? s[i].part_name : "-", s[i].part_name[0] != '\0' ? s[i].quantity : 0);
}

static void add(uint32_t part, const char* kerbal, const char* name, int slot, uint32_t flags) {
    CHECK(kspcore_inventory_hold_new(sim, name) == 1);
    CHECK(kspcore_inventory_put(sim, part, kerbal, slot, flags) == 1);
}

static void drop_from(uint32_t part, const char* kerbal, int slot) {
    CHECK(kspcore_inventory_pick(sim, part, kerbal, slot, KSPCORE_INVENTORY_MODIFIER) == 1);
    CHECK(kspcore_inventory_discard(sim) == 1);
}

static void vab(const char* craft, char name[3][64]) {
    kspcore_inventory_container c[16];
    const kspcore_editor_seat* seats;
    char saved[1200];
    uint32_t n, i, pod;
    size_t s, n_seats;
    int k = 0, seat = -1;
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
        if (c[i].kerbal[0] != '\0' && k < 3) snprintf(name[k++], 64, "%s", c[i].kerbal);
    CHECK(k == 3);

    add(pod, "", "evaRepairKit", 0, 0);
    add(pod, "", "evaRepairKit", 0, 0); /* two kits in one slot */
    add(pod, "", "groundLight1", 1, 0);

    /* the third kerbal leaves its seat while its parachute is on the cursor */
    CHECK(kspcore_inventory_pick(sim, pod, name[2], 0, 0) == 1);
    n_seats = kspcore_editor_crew(sim, &seats);
    for (s = 0; s < n_seats; ++s)
        if (strcmp(seats[s].kerbal, name[2]) == 0) {
            seat = (int)s;
            break;
        }
    CHECK(seat >= 0);
    CHECK(kspcore_editor_crew_assign(sim, seats[seat].part_id, seats[seat].seat, "") == 1);
    frames(2);
    record("return-gone", kspcore_inventory_return(sim));
    held_("return-gone");
    slots_of("return-gone", pod, "");

    /* every slot of the pod is taken now: one swap, then two */
    CHECK(kspcore_inventory_pick(sim, pod, "", 0, 0) == 1);
    record("swap-1", kspcore_inventory_put(sim, pod, "", 1, 0));
    held_("swap-1");
    record("return-1", kspcore_inventory_return(sim));
    held_("return-1");
    slots_of("return-1", pod, "");

    CHECK(kspcore_inventory_pick(sim, pod, "", 0, 0) == 1);
    record("swap-a", kspcore_inventory_put(sim, pod, "", 1, 0));
    record("swap-b", kspcore_inventory_put(sim, pod, "", 2, 0));
    held_("swap-b");
    record("return-2", kspcore_inventory_return(sim));
    held_("return-2");
    slots_of("return-2", pod, "");

    /* a save made with the swapped part on the cursor */
    CHECK(kspcore_inventory_pick(sim, pod, "", 0, 0) == 1);
    record("swap-save", kspcore_inventory_put(sim, pod, "", 1, 0));
    CHECK(kspcore_editor_save(sim, 1) == 1);
    snprintf(saved, sizeof saved, "%s", kspcore_editor_saved_path(sim));
    held_("after-save");
    CHECK(kspcore_editor_load_craft(sim, saved, 0) == 1);
    frames(10);
    pod = part_named(pod_name);
    slots_of("reloaded", pod, "");

    drop_from(pod, "", 0); /* the launched craft keeps two free slots */
    drop_from(pod, "", 2);
    add(pod, "", "groundLight1", 1, 0); /* two lamps */
}

/* ---- repairs ------------------------------------------------------------------------------------------------------------------ */

static char* slurp(const char* path, size_t* size) {
    FILE* f = fopen(path, "rb");
    char* text;
    long n;
    CHECK(f != NULL);
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    text = (char*)malloc((size_t)n + 1);
    CHECK(fread(text, 1, (size_t)n, f) == (size_t)n);
    text[n] = '\0';
    fclose(f);
    *size = (size_t)n;
    return text;
}

/* breaks the first wheel-damage module and cuts the first ship parachute of the save */
static void break_save(const char* path) {
    static const struct {
        const char* module;
        const char* from;
        const char* to;
    } edits[3] = {{"AdvancedParams", "EnableKerbalExperience = False", "EnableKerbalExperience = True"}, {"name = ModuleWheelDamage", "isDamaged = False", "isDamaged = True"}, {"name = ModuleParachute", "persistentState = STOWED", "persistentState = CUT"}};
    int e;
    for (e = 0; e < 3; ++e) {
        size_t size;
        char* text = slurp(path, &size);
        char* at = strstr(text, edits[e].module);
        FILE* f;
        CHECK(at != NULL);
        at = strstr(at, edits[e].from);
        CHECK(at != NULL);
        f = fopen(path, "wb");
        CHECK(f != NULL);
        fwrite(text, 1, (size_t)(at - text), f);
        fputs(edits[e].to, f);
        fputs(at + strlen(edits[e].from), f);
        fclose(f);
        free(text);
    }
}

/* the part that offers this button to the active vessel, 0: none */
static uint32_t offering(const char* event, int32_t* module_index) {
    uint32_t i;
    for (i = 0; i < snap()->part_count; ++i) {
        kspcore_part_window_item items[64];
        const uint32_t id = snap()->parts[i].id;
        const size_t n = kspcore_part_window(sim, id, items, 64);
        size_t k;
        for (k = 0; k < n && k < 64; ++k)
            if (items[k].kind == KSPCORE_PART_ITEM_EVENT && strcmp(items[k].name, event) == 0) {
                if (module_index != NULL) *module_index = items[k].module_index;
                return id;
            }
    }
    return 0;
}

static void press(const char* event) {
    int32_t module_index = 0;
    const uint32_t id = offering(event, &module_index);
    CHECK(id != 0);
    n_seen = 0;
    command(KSPCORE_CMD_PART_EVENT, (int)id, module_index + 1, 0.0, 0.0, event);
    frames(5);
}

/* these two keys carry a level number (<<1>>), so the posted text is compared up to the placeholder */
static int has_message_start(const char* key) {
    const char* text = kspcore_game_localize(key, NULL);
    const char* hole;
    int i;
    CHECK(text != NULL && text[0] != '#' && text[0] != '\0');
    hole = strstr(text, "<<");
    for (i = 0; i < n_seen; ++i)
        if (seen[i].kind == KSPCORE_EVENT_SCREEN_MESSAGE && strncmp(seen[i].text, text, hole != NULL ? (size_t)(hole - text) : strlen(text) + 1) == 0) return 1;
    return 0;
}

static void messages(const char* tag) {
    int i;
    for (i = 0; i < n_seen; ++i)
        if (seen[i].kind == KSPCORE_EVENT_SCREEN_MESSAGE) printf("%s: message %s\n", tag, seen[i].text);
    fprintf(out, "message\t%s\t%d\t%d\n", tag, has_message_start("#autoLOC_246904") || has_message_start("#autoLOC_214609"), n_seen > 0);
}

/* one repair button: is it offered, what the screen says when it is pressed, is it offered still */
static void attempt(const char* tag, const char* event) {
    frames(30);
    fprintf(out, "offered\t%s\t%d\n", tag, offering(event, NULL) != 0);
    if (offering(event, NULL) != 0) {
        press(event);
        messages(tag);
        fprintf(out, "still-offered\t%s\t%d\n", tag, offering(event, NULL) != 0);
    }
}

/* the point (body-fixed, as the snapshot's) in the pod's own frame, which is the vessel's: the pod is Kerbal X's root part */
static void in_pod_frame(uint32_t pod, const double* at, double* local) {
    const kspcore_snapshot_view* v = snap();
    uint32_t i;
    for (i = 0; i < v->part_count; ++i)
        if (v->parts[i].id == pod) {
            const float* q = v->parts[i].rotation;
            const double x = -q[0], y = -q[1], z = -q[2], w = q[3];
            double d[3], t[3];
            int k;
            for (k = 0; k < 3; ++k) d[k] = at[k] - v->parts[i].position[k];
            t[0] = 2.0 * (y * d[2] - z * d[1]);
            t[1] = 2.0 * (z * d[0] - x * d[2]);
            t[2] = 2.0 * (x * d[1] - y * d[0]);
            local[0] = d[0] + w * t[0] + y * t[2] - z * t[1];
            local[1] = d[1] + w * t[1] + z * t[0] - x * t[2];
            local[2] = d[2] + w * t[2] + x * t[1] - y * t[0];
            return;
        }
    CHECK(0);
}

/* moves the part that holds `module` (the first one in the save) to `at` in the vessel's frame */
static void move_part(const char* path, const char* module, const double* at) {
    size_t size;
    char* text = slurp(path, &size);
    char* found = strstr(text, module);
    char* part = NULL;
    char* from;
    char* to;
    char* p;
    FILE* f;
    CHECK(found != NULL);
    for (p = strstr(text, "PART\r\n"); p != NULL && p < found; p = strstr(p + 1, "PART\r\n")) part = p;
    for (p = strstr(text, "PART\n"); p != NULL && p < found; p = strstr(p + 1, "PART\n")) part = p;
    CHECK(part != NULL);
    from = strstr(part, "\tposition = ");
    CHECK(from != NULL && from < found);
    to = strpbrk(from, "\r\n");
    f = fopen(path, "wb");
    CHECK(f != NULL);
    fwrite(text, 1, (size_t)(from - text), f);
    fprintf(f, "\tposition = %.9g,%.9g,%.9g", at[0], at[1], at[2]);
    fputs(to, f);
    fclose(f);
    free(text);
}

/* Kerbal X with `who` outside. No crewed pod of the test data has both a leg and a parachute within the buttons' 4 m of its stand-in
 * hatch, so the save puts them there: 2.5 m below and above where the kerbal hangs. */
static void repairs(const char* craft, const char* who) {
    char path[1200];
    double local[3];
    uint32_t pod, kerbal, self, i;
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
    add(pod, "", "evaRepairKit", 0, 0);
    add(pod, "", "evaRepairKit", 0, 0);
    pad();

    CHECK(kspcore_game_quicksave(sim) == 1);
    snprintf(path, sizeof path, "%s/%s/quicksave.sfs", saves_dir, save_folder);
    pod = part_named(pod_name);
    kerbal = leave(pod, who);
    {
        const kspcore_snapshot_view* v = snap();
        const double* at = NULL;
        for (i = 0; i < v->part_count; ++i)
            if (v->parts[i].vessel_id == (int32_t)kerbal) at = v->parts[i].position;
        CHECK(at != NULL);
        in_pod_frame(pod, at, local);
    }
    printf("the kerbal hangs at %.2f %.2f %.2f of the pod\n", local[0], local[1], local[2]);
    break_save(path);
    local[1] -= 2.5; /* below and above the kerbal, clear of the hatch (+y is the rocket's axis) */
    move_part(path, "name = ModuleWheelDamage", local);
    local[1] += 5.0;
    move_part(path, "name = ModuleParachute", local);
    CHECK(kspcore_game_quickload(sim) == 1);
    frames(2);
    enter_flight();
    frames(60);

    pod = part_named(pod_name);
    kerbal = leave(pod, who);
    attempt("repack", "Repack");
    attempt("leg", "EventRepairExternal");
    /* the jetpack's slot for the two kits of the pod, then the jetpack where they were */
    pod = part_named(pod_name);
    self = kerbal_container("");
    CHECK(self != 0);
    CHECK(kspcore_inventory_pick(sim, pod, "", 0, KSPCORE_INVENTORY_MODIFIER) == 1);
    record("kits-swap", kspcore_inventory_put(sim, self, "", 1, 0));
    record("jetpack-away", kspcore_inventory_put(sim, pod, "", 0, 0));
    slots_of("kits-taken", self, "");
    attempt("leg-with-kits", "EventRepairExternal");
    slots_of("kits-used", self, "");
}

/* ---- the overlap of a placement ------------------------------------------------------------------------------------------------ */

static int ghost(uint32_t self, int slot, kspcore_inventory_placement* q) {
    int f;
    CHECK(kspcore_inventory_place(sim, self, slot) == 1);
    memset(q, 0, sizeof *q);
    q->struct_size = sizeof *q;
    for (f = 0; f < 100; ++f) {
        frames(1);
        if (kspcore_inventory_get_placement(sim, q) == 1 && q->ready) break;
    }
    CHECK(q->ready);
    frames(5);
    CHECK(kspcore_inventory_get_placement(sim, q) == 1);
    return (int)q->ok;
}

static void placing(char name[3][64]) {
    uint32_t pod = part_named(pod_name), kerbal, self;
    kspcore_inventory_placement q;
    int before, w, f, ok = 0;
    kerbal = leave(pod, name[2]);
    pod = part_named(pod_name);
    self = kerbal_container("");
    CHECK(self != 0);
    /* both of its parts into the pod's free slots, a lamp into each of its own */
    CHECK(kspcore_inventory_pick(sim, self, "", 0, 0) == 1);
    CHECK(kspcore_inventory_put(sim, pod, "", 0, 0) == 1);
    CHECK(kspcore_inventory_pick(sim, self, "", 1, 0) == 1);
    CHECK(kspcore_inventory_put(sim, pod, "", 2, 0) == 1);
    CHECK(kspcore_inventory_pick(sim, pod, "", 1, 0) == 1);
    record("lamp-a", kspcore_inventory_put(sim, self, "", 0, 0));
    CHECK(kspcore_inventory_pick(sim, pod, "", 1, 0) == 1);
    record("lamp-b", kspcore_inventory_put(sim, self, "", 1, 0));
    slots_of("lamps", self, "");
    until("Ladder (Idle)", 0, kerbal, 100);
    until("Ladder (End Reached)", KEY_S, kerbal, 3000);
    tap(32);
    until("Idle (Grounded)", 0, kerbal, 600);
    for (w = 0; w < 8 && !ok; ++w) {
        for (f = 0; f < 300; ++f) {
            int32_t key = 119; /* W */
            frame_keys(&key, 1);
        }
        look(kerbal);
        until("Idle (Grounded)", 0, kerbal, 600);
        frames(50);
        self = kerbal_container("");
        ok = ghost(self, 0, &q);
        CHECK(kspcore_inventory_place_cancel(sim) == 1);
        frames(100);
    }
    CHECK(ok);
    self = kerbal_container("");
    before = vessel_count();
    fprintf(out, "ghost\tfirst\t%d\n", ghost(self, 0, &q));
    CHECK(kspcore_inventory_place_confirm(sim) == 1);
    frames(300);
    fprintf(out, "vessels\tfirst\t%d\n", vessel_count() - before);
    slots_of("after-first", self, "");

    /* the second lamp at the same place */
    fprintf(out, "ghost\tsecond\t%d\n", ghost(self, 1, &q));
    CHECK(kspcore_inventory_place_confirm(sim) == 1);
    frames(10);
    fprintf(out, "still-placing\t%d\n", kspcore_inventory_get_placement(sim, &q) == 1);
    fprintf(out, "vessels\tsecond\t%d\n", vessel_count() - before);
    CHECK(kspcore_inventory_place_cancel(sim) == 1);
    frames(100);
    slots_of("after-second", self, "");
}

/* WP-33c: two lamps in one slot, placed one after the other, saved and loaded in between, then both retrieved */
static void save_and_load(void) {
    int i;
    n_seen = 0;
    CHECK(kspcore_game_quicksave(sim) == 1);
    CHECK(kspcore_game_quickload(sim) == 1);
    for (i = 0; i < 20 && requested_scene() < 0; ++i) frames(1);
    enter_flight();
    frames(90);
}

static void state_(const char* tag, int before) {
    fprintf(out, "vessels\t%s\t%d\n", tag, vessel_count() - before);
    slots_of(tag, kerbal_container(""), "");
}

/* walks on until the ghost of the lamp in slot 0 can be put down, and leaves it out */
static void find_place(uint32_t kerbal) {
    kspcore_inventory_placement q;
    int w, f, ok = 0;
    for (w = 0; w < 8 && !ok; ++w) {
        for (f = 0; f < 300; ++f) {
            int32_t key = 119; /* W */
            frame_keys(&key, 1);
        }
        look(kerbal);
        until("Idle (Grounded)", 0, kerbal, 600);
        frames(50);
        ok = ghost(kerbal_container(""), 0, &q);
        if (!ok) {
            CHECK(kspcore_inventory_place_cancel(sim) == 1);
            frames(100);
        }
    }
    CHECK(ok);
}

static void retrieve(void) {
    press("RetrievePart");
    frames(600); /* the retraction, after which the placed vessel is gone */
}

/* `who` outside and on the ground, its own parts left in the pod, `lamps` of the pod's in its first slot and the kits of the pod in its
 * second; KSPCORE_INVENTORY_MODIFIER in `how` takes the whole stack */
static uint32_t outfit(const char* who, uint32_t how, int kits_along) {
    uint32_t pod = part_named(pod_name), kerbal, self;
    kerbal = leave(pod, who);
    pod = part_named(pod_name);
    self = kerbal_container("");
    CHECK(self != 0);
    CHECK(kspcore_inventory_pick(sim, self, "", 0, 0) == 1);
    CHECK(kspcore_inventory_put(sim, pod, "", 0, 0) == 1);
    CHECK(kspcore_inventory_pick(sim, pod, "", 1, how) == 1);
    record("lamps", kspcore_inventory_put(sim, self, "", 0, 0));
    /* the jetpack takes the place the lamps left, or swaps with the lamp left there, which then goes to the kits' old slot */
    CHECK(kspcore_inventory_pick(sim, self, "", 1, 0) == 1);
    if (how != 0) {
        CHECK(kspcore_inventory_put(sim, pod, "", 1, 0) == 1);
    } else {
        CHECK(kspcore_inventory_put(sim, pod, "", 1, 0) == 2);
        CHECK(kspcore_inventory_return(sim) == 1);
    }
    if (kits_along) {
        CHECK(kspcore_inventory_pick(sim, pod, "", 2, KSPCORE_INVENTORY_MODIFIER) == 1);
        record("kits", kspcore_inventory_put(sim, self, "", 1, 0));
    }
    until("Ladder (Idle)", 0, kerbal, 100);
    until("Ladder (End Reached)", KEY_S, kerbal, 3000);
    tap(32);
    until("Idle (Grounded)", 0, kerbal, 600);
    return kerbal;
}

static void place(uint32_t kerbal) {
    find_place(kerbal);
    CHECK(kspcore_inventory_place_confirm(sim) == 1);
    frames(300);
}

static void stacked(const char* who) {
    kspcore_inventory_placement q;
    const uint32_t kerbal = outfit(who, KSPCORE_INVENTORY_MODIFIER, 0);
    uint32_t self;
    const int before = vessel_count();
    state_("start", before);
    place(kerbal);
    state_("first-placed", before);
    save_and_load();
    state_("first-loaded", before);

    /* the slot emptied while a ghost is out: nothing is placed */
    look(kerbal);
    until("Idle (Grounded)", 0, kerbal, 600);
    self = kerbal_container("");
    ghost(self, 0, &q);
    CHECK(kspcore_inventory_pick(sim, self, "", 0, 0) == 1);
    CHECK(kspcore_inventory_place_confirm(sim) == 1);
    frames(30);
    fprintf(out, "still-placing\t%d\n", kspcore_inventory_get_placement(sim, &q) == 1);
    record("return", kspcore_inventory_return(sim));
    frames(100);
    state_("emptied", before);

    place(kerbal);
    state_("second-placed", before);
    save_and_load();
    state_("second-loaded", before);

    look(kerbal);
    until("Idle (Grounded)", 0, kerbal, 600);
    frames(30);
    retrieve();
    state_("one-back", before);
    save_and_load();
    state_("one-back-loaded", before);
    look(kerbal);
    frames(30);
    retrieve();
    state_("both-back", before);
    save_and_load();
    state_("both-back-loaded", before);
}

/* the last free slot taken after the button was shown: the lamp stays where it stands. One lamp and two kits: a second slot of kits and the
 * lamp are within the kerbal's volume, so only the slot is missing */
static void refused(const char* who) {
    const uint32_t kerbal = outfit(who, 0, 1);
    uint32_t self;
    const int before = vessel_count();
    place(kerbal);
    state_("placed", before);
    look(kerbal);
    until("Idle (Grounded)", 0, kerbal, 600);
    self = kerbal_container("");
    CHECK(kspcore_inventory_pick(sim, self, "", 1, 0) == 1); /* one kit on the cursor, one slot free */
    frames(30);
    CHECK(offering("RetrievePart", NULL) != 0);
    CHECK(kspcore_inventory_put(sim, self, "", 0, 0) == 1);
    retrieve();
    state_("full", before);
}

int main(int argc, char** argv) {
    char name[3][64];
    if (argc < 8) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir craft extraction_root out_file [repairing_kerbal]\n", argv[0]);
        return 2;
    }
    extraction_root = argv[6];
    out = fopen(argv[7], "w");
    CHECK(out != NULL);
    setvbuf(out, NULL, _IONBF, 0);
    start_game(argc, argv, "wp33c");
    snprintf(pod_name, sizeof pod_name, "mk1-3pod");
    if (argc > 8 && strcmp(argv[8], "stack") == 0) {
        vab(argv[5], name);
        pad();
        stacked(name[2]);
    } else if (argc > 8 && strcmp(argv[8], "refused") == 0) {
        vab(argv[5], name);
        add(part_named(pod_name), "", "evaRepairKit", 2, 0);
        add(part_named(pod_name), "", "evaRepairKit", 2, 0);
        pad();
        refused(name[2]);
    } else if (argc > 8) {
        repairs(argv[5], argv[8]);
    } else {
        vab(argv[5], name);
        pad();
        placing(name);
    }
    fclose(out);
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_inventory_full: done\n");
    return 0;
}
