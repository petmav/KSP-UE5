/*
 * WP-43d: the flight information panels (kspcore_panels.h) over scripted hosted flights of a ship with a cockpit and two cabins.
 *
 * Where the expected values come from:
 *  - clocks: the quicksave's UT and mission time, in Kerbin's calendar (6 h days, 426-day years);
 *  - vessel panel: the snapshot's part count, the save's part masses and resource amounts, the orbit the test writes;
 *  - planet panels: the radius, surface gravity, rotation and sphere of influence of Kerbin and the Mun as the game publishes them, put
 *    through g0 = 9.80665 and G = 6.67408e-11 (CelestialBody.cs:461) here;
 *  - unowned object: the DISCOVERY node of the asteroid the test copies into the save;
 *  - temperatures: a part temperature the test writes into the save.
 * Texts: the C# format strings, with the game's own localisation of each tag.
 *
 *   capi_panels <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft> <asteroid_save>
 */
#include "capi_followups_common.h"
#include "capi_craft.h"
#include "kspcore/kspcore_commnet.h"
#include "kspcore/kspcore_editor.h"
#include "kspcore/kspcore_eva.h"
#include "kspcore/kspcore_panels.h"

#define KEY_ESCAPE 27
#define KEY_F10 291
#define KEY_F11 292
#define PI 3.14159265358979323846

static const char* game_root;  /* argv[1] */

static const char* L(const char* tag) {
    static char ring[8][1024];
    static int at;
    const char* text = kspcore_game_localize(tag, NULL);
    char* out = ring[at = (at + 1) % 8];
    CHECK(text != NULL && text[0] != '#');
    snprintf(out, 1024, "%s", text);
    return out;
}
static const char* Lf(const char* tag, const char* arg) {
    static char ring[8][1024];
    static int at;
    const char* text = kspcore_game_localize(tag, arg);
    char* out = ring[at = (at + 1) % 8];
    CHECK(text != NULL && text[0] != '#');
    snprintf(out, 1024, "%s", text);
    return out;
}
static const char* join(const char* a, const char* b, const char* c) {
    static char ring[8][1024];
    static int at;
    char* out = ring[at = (at + 1) % 8];
    snprintf(out, 1024, "%s%s%s", a, b, c);
    return out;
}
#define TEAL(s) join("<color=#b8f4d1>", s, "</color>")
#define GREEN(s) join("<color=#c8d782>", s, "</color>")
#define EQ(a, b) equal(a, b, __LINE__)
static void equal(const char* a, const char* b, int line) {
    if (strcmp(a, b) == 0) return;
    printf("FAIL line %d: \"%s\" != \"%s\"\n", line, a, b);
    kspcore_game_shutdown();
    exit(1);
}

/* ---- the knowledge base ------------------------------------------------------------------------------------------------------- */

static kspcore_kb_view kb(void) {
    kspcore_kb_view v;
    memset(&v, 0, sizeof v);
    CHECK(kspcore_kb(sim, &v) == 1);
    return v;
}
static const kspcore_kb_row* rows;
static size_t n_rows;
static void panel(int app) {
    size_t i;
    n_rows = kspcore_kb_panel(sim, app, &rows);
    for (i = 0; i < n_rows; ++i) {
        printf("  [%d] %s | %s | %s | %s %g\n", rows[i].kind, rows[i].label, rows[i].value, rows[i].extra, rows[i].icon, rows[i].number);
        /* every tag resolved */
        CHECK(strstr(rows[i].label, "#auto") == NULL && strstr(rows[i].value, "#auto") == NULL && strstr(rows[i].extra, "#auto") == NULL);
    }
}
/* the value of the pair labelled with the game's text of `tag` */
static const char* pair(const char* tag) {
    const char* key = L(tag);
    size_t i;
    for (i = 0; i < n_rows; ++i)
        if (rows[i].kind == KSPCORE_KB_ROW_PAIR && strcmp(rows[i].label, key) == 0) return rows[i].value;
    printf("no pair %s (%s)\n", tag, key);
    CHECK(0);
    return "";
}
static int has_pair(const char* tag) {
    const char* key = L(tag);
    size_t i;
    for (i = 0; i < n_rows; ++i)
        if (rows[i].kind == KSPCORE_KB_ROW_PAIR && strcmp(rows[i].label, key) == 0) return 1;
    return 0;
}
static int has_row(int kind, const char* label) {
    size_t i;
    for (i = 0; i < n_rows; ++i)
        if (rows[i].kind == kind && strcmp(rows[i].label, label) == 0) return 1;
    return 0;
}
static double number_in(const char* text) { /* the first number of a text behind its colour tag, group separators dropped */
    char digits[64];
    size_t n = 0;
    const char* p = strchr(text, '>');
    p = p != NULL && p[1] != '\0' ? p + 1 : text;
    while (*p != '\0' && (*p < '0' || *p > '9') && *p != '-') ++p;
    for (; *p != '\0' && n < 63 && ((*p >= '0' && *p <= '9') || *p == '.' || *p == ',' || *p == '-'); ++p)
        if (*p != ',') digits[n++] = *p;
    digits[n] = '\0';
    CHECK(n > 0);
    return atof(digits);
}

/* ---- clocks ------------------------------------------------------------------------------------------------------------------- */

static kspcore_time_view clock_view(void) {
    kspcore_time_view t;
    memset(&t, 0, sizeof t);
    CHECK(kspcore_time_readout(sim, &t) == 1);
    return t;
}

static void check_clocks(void) {
    kspcore_confignode* root;
    double ut, met;
    char mt[128], universal[128];
    long s, m;
    kspcore_time_view t;
    CHECK(kspcore_game_quicksave(sim) == 1);
    root = load_save("quicksave");
    ut = number(flight_state(root), "UT");
    met = number(vessel_node(root, active()->id, NULL), "met");
    kspcore_confignode_release(root);

    t = clock_view();
    CHECK(t.met_mode == 0 && t.clock_color == KSPCORE_CLOCK_GREEN && t.mode == 0 && t.rate_index == 0 && t.high_shown == 1);
    CHECK(met >= 0.0 && met < 60.0);
    snprintf(mt, sizeof mt, "%s 0%s, 0%s, 00:00:%02d", L("#autoLOC_7003242"), L("#autoLOC_7003243"), L("#autoLOC_7003244"), (int)met);
    EQ(t.clock_text, mt);
    EQ(t.clock_button_text, L("#autoLOC_900615"));
    command(KSPCORE_CMD_CLOCK_MODE, 0, 0, 0, 0, NULL);
    t = clock_view();
    CHECK(t.met_mode == 1);
    s = (long)(ut + 0.02); /* one frame after the save */
    m = s % 21600;
    snprintf(universal, sizeof universal, "%s%ld, %s%02ld, %02ld:%02ld:%02ld", L("#autoLOC_6002344"), s / 9201600 + 1, L("#autoLOC_6002345"),
             s % 9201600 / 21600 + 1, m / 3600, m % 3600 / 60, m % 60);
    printf("  %s | %s | %s\n", mt, t.clock_text, t.date_text);
    EQ(t.clock_text, universal);
    EQ(t.clock_button_text, L("#autoLOC_6001498"));
    command(KSPCORE_CMD_CLOCK_MODE, 0, 0, 0, 0, NULL);

    EQ(t.tooltips[0], L("#autoLoc_6002188"));
    EQ(t.tooltips[7], L("#autoLoc_6002184"));
    CHECK(t.max_rails_index == 7); /* standing on the ground: every rate */
    command(KSPCORE_CMD_TIME_WARP_BUTTON, 1, 0, 0, 0, NULL);
    frames(100);
    t = clock_view();
    printf("  warp button 1: mode %d index %d rate %g, max rails %d\n", t.mode, t.rate_index, t.rate, t.max_rails_index);
    CHECK(t.rate_index == (int)snap()->frame.warp_index && t.mode == snap()->frame.warp_mode);
    command(KSPCORE_CMD_TIME_WARP_BUTTON, 0, 0, 0, 0, NULL);
    frames(100);
    CHECK(clock_view().rate_index == 0);
}

/* ---- action groups ------------------------------------------------------------------------------------------------------------ */

static kspcore_action_app actions(void) {
    kspcore_action_app a;
    memset(&a, 0, sizeof a);
    CHECK(kspcore_action_groups_app(sim, &a) == 1);
    return a;
}

/* press, then the frame that reports the release */
static void press_release(int32_t key) {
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

static int pause_presses(void) {
    kspcore_pause_menu m;
    memset(&m, 0, sizeof m);
    m.struct_size = sizeof m;
    CHECK(kspcore_game_pause_menu(sim, &m) == 1);
    return (int)m.pause_key_serial;
}

static void check_action_groups(void) {
    const kspcore_editor_action_group* groups;
    const kspcore_editor_action_item* items;
    kspcore_editor_action_panel p;
    kspcore_action_app a = actions();
    size_t n, i, count, custom = (size_t)-1;
    uint32_t part = 0;
    int32_t module = 0;
    char name[128];
    double ut;
    int serial;
    CHECK(a.available == 1 && a.group_override == 0 && a.additional == 0 && a.button_count == 1 && a.edit_shown == 1 && a.editor_open == 0);
    EQ(a.override_text, "");
    EQ(a.buttons[0], L("#autoLOC_6013000"));
    EQ(a.edit_text, L("#autoLOC_6011122"));
    command(KSPCORE_CMD_ACTION_SET_STEP, -1, 0, 0, 0, NULL);
    a = actions();
    CHECK(a.group_override == 4);
    EQ(a.override_text, "4");
    command(KSPCORE_CMD_ACTION_SET_STEP, 1, 0, 0, 0, NULL);
    CHECK(actions().group_override == 0);
    command(KSPCORE_CMD_ACTION_SET_SELECT, 2, 0, 0, 0, NULL);
    CHECK(actions().group_override == 2);
    command(KSPCORE_CMD_ACTION_SET_SELECT, 0, 0, 0, 0, NULL);
    CHECK((actions().groups_on & 8u) == 0); /* KSPActionGroup.Light */
    command(KSPCORE_CMD_ACTION_GROUP, 8, 0, 0, 0, NULL);
    CHECK((actions().groups_on & 8u) != 0);
    command(KSPCORE_CMD_ACTION_GROUP, 8, 0, 0, 0, NULL);

    /* the editor */
    CHECK(kspcore_editor_action_groups(sim, &groups) == 0);
    command(KSPCORE_CMD_ACTION_EDITOR, 1, 0, 0, 0, NULL);
    CHECK(actions().editor_open == 1);
    frames(40); /* 0.8 s: the panel has slid in and the game stands still */
    ut = snap()->frame.ut;
    frames(20);
    CHECK(snap()->frame.ut == ut);
    n = kspcore_editor_action_groups(sim, &groups);
    CHECK(n > 17);
    for (i = 0; i < n; ++i)
        if (groups[i].type == 0 && strcmp(groups[i].name, "Custom01") == 0) custom = i;
    CHECK(custom != (size_t)-1);
    command(KSPCORE_CMD_EDITOR_ACTION_GROUP, groups[custom].type, groups[custom].group, 0, 0, NULL);
    memset(&p, 0, sizeof p);
    CHECK(kspcore_editor_action_panel_get(sim, &p) == 1);
    CHECK(p.unlocked == 1 && p.group == 128 && p.set == 0 && p.selected_count == 0);
    for (i = 0; i < snap()->part_count && part == 0; ++i) {
        size_t k;
        count = kspcore_editor_actions_of_part(sim, snap()->parts[i].id, &items);
        for (k = 0; k < count; ++k)
            if (items[k].kind == KSPCORE_ACTION_ITEM_ACTION && items[k].groups == 0) {
                part = snap()->parts[i].id;
                module = items[k].module_index;
                snprintf(name, sizeof name, "%s", items[k].name);
                break;
            }
    }
    CHECK(part != 0);
    command(KSPCORE_CMD_EDITOR_ACTION_PART, (int)part, 0, 0, 0, NULL);
    command(KSPCORE_CMD_EDITOR_ACTION_ADD, (int)part, module, 0, 0, name);
    count = kspcore_editor_group_actions(sim, 0, &items);
    for (i = 0; i < count; ++i)
        if (items[i].kind == KSPCORE_ACTION_ITEM_ACTION && items[i].part_id == part && strcmp(items[i].name, name) == 0) break;
    CHECK(i < count);
    printf("  action group editor: %s of part %u is in Custom01\n", name, part);

    serial = pause_presses();
    press_release(KEY_ESCAPE);
    CHECK(actions().editor_open == 0 && pause_presses() == serial);
    ut = snap()->frame.ut;
    frames(20);
    CHECK(snap()->frame.ut > ut);
    CHECK(kspcore_editor_action_groups(sim, &groups) == 0);
}

/* ---- temperature gauges ------------------------------------------------------------------------------------------------------- */

static kspcore_temperature_view temperatures(void) {
    kspcore_temperature_view t;
    memset(&t, 0, sizeof t);
    CHECK(kspcore_temperature(sim, &t) == 1);
    return t;
}
static const kspcore_temperature_gauge* gauge(const kspcore_temperature_view* t, uint32_t part) {
    uint32_t i;
    for (i = 0; i < t->gauge_count; ++i)
        if (t->gauges[i].part_id == part) return &t->gauges[i];
    return NULL;
}
static int message_in_slot(const char* text) {
    int i;
    for (i = 0; i < n_seen; ++i)
        if (seen[i].kind == KSPCORE_EVENT_SCREEN_MESSAGE && seen[i].a == 3 && seen[i].b == 6 && strcmp(seen[i].text, text) == 0) return 1;
    return 0;
}
static void gauges_to(int mode) {
    while (temperatures().mode != mode) command(KSPCORE_CMD_TEMPERATURE_GAUGES, 0, 0, 0, 0, NULL);
}

static void check_temperature_switches(void) {
    static const char* const kMode[4] = {"#autoLOC_135690", "#autoLOC_135693", "#autoLOC_135696", "#autoLOC_135699"};
    int i;
    gauges_to(0);
    CHECK(temperatures().active == 0 && temperatures().gauge_count == 0);
    for (i = 1; i <= 4; ++i) {
        n_seen = 0;
        tap(KEY_F10);
        CHECK(temperatures().mode == i % 4);
        CHECK(message_in_slot(join(L("#autoLOC_135685"), L(kMode[i % 4]), "")));
    }
    n_seen = 0;
    tap(KEY_F11);
    CHECK(temperatures().overlay == 1 && message_in_slot(join(L("#autoLOC_6003106"), ": ", L("#autoLOC_6001072"))));
    n_seen = 0;
    command(KSPCORE_CMD_TEMPERATURE_OVERLAY, 0, 0, 0, 0, NULL);
    CHECK(temperatures().overlay == 0 && message_in_slot(join(L("#autoLOC_6003106"), ": ", L("#autoLOC_6001071"))));
}

/* one part was saved at 1800 K */
static void check_hot_part(uint32_t hot) {
    kspcore_temperature_view t;
    const kspcore_temperature_gauge* g;
    int mode;
    uint32_t i, shown = 0;
    for (mode = 1; mode <= 3; ++mode) {
        gauges_to(mode);
        t = temperatures();
        CHECK(t.active == 1 && t.gauge_count > 40);
        g = gauge(&t, hot);
        CHECK(g != NULL);
        printf("  mode %d: hot part value %.4f, bar %d, edge %d\n", mode, g->value, g->gauge_shown, g->highlight);
        CHECK(g->value > 0.7f && g->value < 1.0f);
        CHECK(g->color[0] == g->value && fabs(g->color[1] - (1.0f - g->value)) < 1e-6 && g->color[2] == 0.0f && g->color[3] == 1.0f);
        CHECK(g->gauge_shown == (mode & 1) && g->highlight == (mode >> 1));
    }
    for (i = 0; i < t.gauge_count; ++i)
        if (t.gauges[i].value < 0.5f) {
            CHECK(t.gauges[i].gauge_shown == 0 && t.gauges[i].highlight == 0);
            ++shown;
        }
    CHECK(shown > 40);
    gauges_to(0);
    { /* F10 saves the game settings: never into the game's own folder */
        char path[1024];
        FILE* f;
        snprintf(path, sizeof path, "%s/settings.cfg", game_root);
        f = fopen(path, "rb");
        CHECK(f == NULL);
    }
}

/* ---- portraits ---------------------------------------------------------------------------------------------------------------- */

static kspcore_portrait_view portraits(void) {
    kspcore_portrait_view v;
    memset(&v, 0, sizeof v);
    CHECK(kspcore_portraits(sim, &v) == 1);
    return v;
}

struct member {
    uint32_t part;
    char name[64], trait[32];
    int level;
};
/* the crew of the parts in the snapshot's order (kspcore_eva_crew), by seat */
static int aboard(struct member* out) {
    int n = 0, seat;
    uint32_t i;
    for (i = 0; i < snap()->part_count; ++i) {
        kspcore_eva_crew_member crew[4];
        const size_t count = kspcore_eva_crew(sim, snap()->parts[i].id, crew, 4);
        size_t k;
        for (seat = 0; seat < 4; ++seat)
            for (k = 0; k < count && k < 4; ++k)
                if (crew[k].seat == seat) {
                    out[n].part = snap()->parts[i].id;
                    snprintf(out[n].name, sizeof out[n].name, "%s", crew[k].name);
                    snprintf(out[n].trait, sizeof out[n].trait, "%s", crew[k].trait);
                    out[n++].level = crew[k].level;
                }
    }
    return n;
}

static void check_portraits(int expected) {
    struct member crew[8];
    const int n = aboard(crew);
    kspcore_portrait_view v = portraits();
    int i, shown = 0;
    CHECK(n == expected && (int)v.portrait_count == n);
    CHECK(v.mode == KSPCORE_PORTRAITS_IVA && v.max_capacity == 2); /* floor((1280 - 640 - 280) / 128) */
    CHECK(v.capacity == 2 && v.first == 0 && v.picture_enabled == 1);
    for (i = 0; i < n; ++i) {
        int k;
        const kspcore_portrait* p = NULL;
        for (k = 0; k < n; ++k)
            if (strcmp(v.portraits[k].name, crew[i].name) == 0) p = &v.portraits[k];
        CHECK(p != NULL);
        CHECK(p->part_id == crew[i].part && p->level == crew[i].level && p->state == KSPCORE_KERBAL_ALIVE);
        EQ(p->role, crew[i].trait);
        CHECK(p->buttons_shown == 1 && p->iva_enabled == 1 && p->gee_shown == 0);
        EQ(p->iva_tooltip, L("#autoLOC_459483"));
        /* MK1CrewCabin has noAutoEVAMulti: only the pilot in the cockpit can leave a ship of several parts from his portrait */
        CHECK(p->eva_enabled == (strcmp(crew[i].name, "Jebediah Kerman") == 0));
        EQ(p->eva_tooltip, L(p->eva_enabled ? "#autoLOC_459494" : "#autoLOC_294622"));
        shown += p->visible;
    }
    CHECK(shown == (n < 2 ? n : 2));
    CHECK(v.arrows_shown == (n > 2) && v.left_enabled == 0 && v.right_enabled == (n > 2));
    CHECK(v.add_shown == (n > 2) && v.remove_shown == 1 && v.add_shown_idle == 0 && v.add_enabled == 0);
    if (n <= 2) return;

    command(KSPCORE_CMD_PORTRAIT_SCROLL, 1, 0, 0, 0, NULL);
    v = portraits();
    CHECK(v.first == 1 && v.left_enabled == 1 && !v.portraits[0].visible && v.portraits[1].visible && v.portraits[2].visible);
    for (i = 0; i < n; ++i) command(KSPCORE_CMD_PORTRAIT_SCROLL, 1, 0, 0, 0, NULL);
    CHECK(portraits().first == n - 2 && portraits().right_enabled == 0);
    command(KSPCORE_CMD_PORTRAIT_SCROLL, -1, 0, 0, 0, NULL);
    CHECK(portraits().first == n - 3);
    command(KSPCORE_CMD_PORTRAIT_SLOTS, -1, 0, 0, 0, NULL);
    CHECK(portraits().capacity == 1 && portraits().add_enabled == 1);
    command(KSPCORE_CMD_PORTRAIT_SLOTS, -1, 0, 0, 0, NULL);
    v = portraits();
    CHECK(v.capacity == 0 && v.add_shown_idle == 1 && v.remove_shown == 0 && v.arrows_shown == 0);
    command(KSPCORE_CMD_PORTRAIT_SLOTS, 1, 0, 0, 0, NULL);
    command(KSPCORE_CMD_PORTRAIT_SLOTS, 1, 0, 0, 0, NULL);
    command(KSPCORE_CMD_PORTRAIT_SLOTS, 1, 0, 0, 0, NULL);
    CHECK(portraits().capacity == 2);
}

/* ---- the edited save: four kerbals aboard, a hot tank, an asteroid ----------------------------------------------------------- */

static void copy_node(const kspcore_confignode* from, kspcore_confignode* to) {
    int i;
    for (i = 0; i < kspcore_confignode_value_count(from); ++i)
        kspcore_confignode_add_value(to, kspcore_confignode_value_name(from, i), kspcore_confignode_value_at(from, i));
    for (i = 0; i < kspcore_confignode_node_count(from); ++i) {
        kspcore_confignode* c = kspcore_confignode_child_at(from, i);
        copy_node(c, kspcore_confignode_add_node(to, kspcore_confignode_name(c)));
    }
}

static void copy_node_without_crew(const kspcore_confignode* from, kspcore_confignode* to) {
    int i;
    for (i = 0; i < kspcore_confignode_value_count(from); ++i)
        if (strcmp(kspcore_confignode_value_name(from, i), "crew") != 0)
            kspcore_confignode_add_value(to, kspcore_confignode_value_name(from, i), kspcore_confignode_value_at(from, i));
    for (i = 0; i < kspcore_confignode_node_count(from); ++i) {
        kspcore_confignode* c = kspcore_confignode_child_at(from, i);
        copy_node_without_crew(c, kspcore_confignode_add_node(to, kspcore_confignode_name(c)));
    }
}

static uint32_t hot_part, rock_id;
static char rock_name[128];
static double rock_observed, rock_lifetime, rock_reference, save_ut;
static int rock_size, n_aboard;

static void make_save(const char* asteroid_save) {
    kspcore_confignode *root, *v, *part, *rocks, *rock, *copy, *roster, *k;
    const char* waiting[4];
    char path[1024];
    int i, n_waiting = 0, next = 0, cabins = 0;
    CHECK(kspcore_game_quicksave(sim) == 1);
    snprintf(path, sizeof path, "%s/%s/quicksave.sfs", saves_dir, save_folder);
    CHECK(drop_space_objects(path));
    root = load_save("quicksave");
    save_ut = number(flight_state(root), "UT");
    v = vessel_node(root, active()->id, NULL);

    roster = child(child(root, "GAME", 0), "ROSTER", 0);
    for (i = 0; (k = kspcore_confignode_get_node(roster, "KERBAL", i)) != NULL && n_waiting < 3; ++i)
        if (strcmp(text_of(k, "state"), "Available") == 0 && strcmp(text_of(k, "type"), "Crew") == 0) waiting[n_waiting++] = text_of(k, "name");
    CHECK(n_waiting == 3);
    for (i = 0; (part = kspcore_confignode_get_node(v, "PART", i)) != NULL; ++i) {
        const char* name = text_of(part, "name");
        if (strcmp(name, "MK1CrewCabin") == 0) {
            const int seats = cabins++ == 0 ? 2 : 1;
            int s;
            for (s = 0; s < seats; ++s, ++next) {
                int j;
                kspcore_confignode_add_value(part, "crew", waiting[next]);
                for (j = 0; (k = kspcore_confignode_get_node(roster, "KERBAL", j)) != NULL; ++j)
                    if (strcmp(text_of(k, "name"), waiting[next]) == 0) {
                        char idx[8];
                        set_value(k, "state", "Assigned");
                        snprintf(idx, sizeof idx, "%d", s);
                        if (kspcore_confignode_get_value(k, "idx", 0) == NULL)
                            kspcore_confignode_add_value(k, "idx", idx);
                        else
                            set_value(k, "idx", idx);
                    }
            }
        }
        if (hot_part == 0 && strcmp(name, "fuelTank.long") == 0) {
            hot_part = (uint32_t)strtoul(text_of(part, "uid"), NULL, 10);
            set_value(part, "temp", "1800");
            set_value(part, "tempExt", "1800");
        }
    }
    CHECK(next == 3 && hot_part != 0);
    n_aboard = 4;

    { /* a second ship of the same parts, nobody aboard, far enough away to stay unloaded */
        kspcore_confignode* far_v = kspcore_confignode_add_node(flight_state(root), "VESSEL");
        kspcore_confignode* p;
        copy_node_without_crew(v, far_v);
        set_value(far_v, "name", "Far Shuttle");
        set_value(far_v, "persistentId", "4340001");
        set_value(far_v, "pid", "43000000000000000000000000000001");
        for (i = 0; (p = kspcore_confignode_get_node(far_v, "PART", i)) != NULL; ++i) {
            char id[32];
            snprintf(id, sizeof id, "%u", 43500000u + (unsigned)i);
            set_value(p, "persistentId", id);
            set_value(p, "uid", id);
        }
        put_into_orbit(far_v, 1, 900000.0, 2.0);
    }
    rocks = kspcore_confignode_load(asteroid_save);
    CHECK(rocks != NULL);
    rock = child(flight_state(rocks), "VESSEL", 0);
    CHECK(strcmp(text_of(rock, "type"), "SpaceObject") == 0);
    rock_id = (uint32_t)strtoul(text_of(rock, "persistentId"), NULL, 10);
    snprintf(rock_name, sizeof rock_name, "%s", text_of(rock, "name"));
    copy = kspcore_confignode_add_node(flight_state(root), "VESSEL");
    copy_node(rock, copy);
    set_number(child(copy, "DISCOVERY", 0), "lastObservedTime", save_ut);
    rock_lifetime = number(child(copy, "DISCOVERY", 0), "lifetime");
    rock_reference = number(child(copy, "DISCOVERY", 0), "refTime");
    rock_size = (int)number(child(copy, "DISCOVERY", 0), "size");
    rock_observed = save_ut;
    kspcore_confignode_release(rocks);
    { /* an orbital survey of the home body (ResourceGameSettings.cs Save: PLANET_SCAN_DATA) */
        kspcore_confignode* game = child(root, "GAME", 0);
        kspcore_confignode *s, *settings = NULL;
        for (i = 0; (s = kspcore_confignode_get_node(game, "SCENARIO", i)) != NULL; ++i)
            if (strcmp(text_of(s, "name"), "ResourceScenario") == 0) break;
        if (s == NULL) {
            s = kspcore_confignode_add_node(game, "SCENARIO");
            kspcore_confignode_add_value(s, "name", "ResourceScenario");
            kspcore_confignode_add_value(s, "scene", "7, 5, 8");
        }
        settings = kspcore_confignode_get_node(s, "RESOURCE_SETTINGS", 0);
        if (settings == NULL) settings = kspcore_confignode_add_node(s, "RESOURCE_SETTINGS");
        kspcore_confignode_add_value(kspcore_confignode_add_node(settings, "PLANET_SCAN_DATA"), "PlanetId", "1");
    }
    store_save(root, "test");
    kspcore_confignode_release(root);
}

/* ---- panels of the map view --------------------------------------------------------------------------------------------------- */

static void focus(const char* name) {
    command(KSPCORE_CMD_MAP_SET_TARGET, 0, 0, 0, 0, name);
    frames(2);
}

/* the mass of a saved vessel: its parts and their resources */
static double saved_mass(const kspcore_confignode* v) {
    static const struct { const char* name; double density; } kDensity[] = {
        {"LiquidFuel", 0.005}, {"Oxidizer", 0.005}, {"SolidFuel", 0.0075}, {"MonoPropellant", 0.004},
        {"ElectricCharge", 0.0}, {"XenonGas", 0.0001}, {"Ablator", 0.001}, {"IntakeAir", 0.005}};
    const kspcore_confignode *p, *r;
    double total = 0.0;
    int i, j;
    for (i = 0; (p = kspcore_confignode_get_node(v, "PART", i)) != NULL; ++i) {
        total += number(p, "mass");
        for (j = 0; (r = kspcore_confignode_get_node(p, "RESOURCE", j)) != NULL; ++j) {
            size_t d;
            for (d = 0; d < sizeof kDensity / sizeof kDensity[0] && strcmp(kDensity[d].name, text_of(r, "name")) != 0; ++d) {}
            CHECK(d < sizeof kDensity / sizeof kDensity[0]);
            total += number(r, "amount") * kDensity[d].density;
        }
    }
    return total;
}

static void check_vessel_panel(void) {
    kspcore_kb_view v = kb();
    kspcore_confignode* root;
    char text[128];
    double mass;
    CHECK(v.shown == 1 && v.target_type == KSPCORE_KB_VESSEL && v.vessel_id == (uint32_t)active()->id && v.body_id == -1);
    CHECK(v.app_count == 2 && v.apps[0].id == KSPCORE_KB_APP_VESSEL_INFO && v.apps[1].id == KSPCORE_KB_APP_VESSEL_CREW);
    EQ(v.apps[0].title, L("#autoLOC_900629"));
    EQ(v.apps[1].title, L("#autoLoc_6002189"));
    CHECK(kspcore_game_quicksave(sim) == 1);
    root = load_save("quicksave");
    mass = saved_mass(vessel_node(root, active()->id, NULL));
    kspcore_confignode_release(root);
    panel(KSPCORE_KB_APP_VESSEL_INFO);
    EQ(rows[0].label, "Slim Shuttle");
    CHECK(has_row(KSPCORE_KB_ROW_SECTION, L("#autoLOC_463431")) && has_row(KSPCORE_KB_ROW_SECTION, L("#autoLOC_463464")));
    CHECK(!has_row(KSPCORE_KB_ROW_SECTION, L("#autoLOC_463486")));
    snprintf(text, sizeof text, "%u", active()->part_count);
    EQ(pair("#autoLOC_900655"), GREEN(text));
    printf("  mass of the saved parts %.4f t, panel %s\n", mass, pair("#autoLOC_900654"));
    CHECK(fabs(number_in(pair("#autoLOC_900654")) - mass) < 0.006);
    EQ(pair("#autoLOC_463444"), GREEN(Lf("#autoLOC_7001301", "Kerbin")));
    EQ(pair("#autoLOC_463448"), GREEN(L("#autoLoc_6002163")));
    CHECK(strstr(pair("#autoLOC_463474"), "0\xC2\xB0 5'") != NULL && strstr(pair("#autoLOC_463474"), "S") != NULL);
    CHECK(strstr(pair("#autoLOC_463478"), "74\xC2\xB0 33'") != NULL && strstr(pair("#autoLOC_463478"), "W") != NULL);
    /* CommNet: the pad is at the home station of the test's cfg, so the link is as strong as a link gets */
    CHECK(has_row(KSPCORE_KB_ROW_SECTION, L("#autoLOC_463541")));
    EQ(pair("#autoLOC_463525"), GREEN("Test Home"));
    CHECK(strstr(pair("#autoLOC_463529"), "m</color>") != NULL && number_in(pair("#autoLOC_463529")) < 1000.0);
    EQ(pair("#autoLOC_463533"), "<color=green>1.00</color>");
    EQ(pair("#autoLOC_463537"), "<color=green>1.00</color>");
}

/* the panel of a ship that is not loaded is built from its saved parts */
static void check_unloaded_panel(void) {
    kspcore_confignode* root;
    double mass;
    char text[32];
    int i;
    const kspcore_confignode* v;
    command(KSPCORE_CMD_MAP_SET_TARGET, 0, 0, 0, 0, "Far Shuttle");
    frames(2);
    CHECK(kb().target_type == KSPCORE_KB_VESSEL && kb().vessel_id == 4340001u);
    CHECK(kspcore_game_quicksave(sim) == 1);
    root = load_save("quicksave");
    v = vessel_node(root, 4340001, NULL);
    CHECK(v != NULL);
    mass = saved_mass(v);
    snprintf(text, sizeof text, "%d", part_nodes(v));
    panel(KSPCORE_KB_APP_VESSEL_INFO);
    EQ(rows[0].label, "Far Shuttle");
    EQ(pair("#autoLOC_900655"), GREEN(text));
    CHECK(fabs(number_in(pair("#autoLOC_900654")) - mass) < 0.006);
    { /* the situation core gives the vessel (the snapshot's), under its own tag: FLYING 8, ORBITING 32 */
        const kspcore_vessel_state* far_state = vessel(4340001);
        CHECK(far_state != NULL && (far_state->situation == 8 || far_state->situation == 32));
        printf("  the far ship's situation: %d\n", far_state->situation);
        EQ(pair("#autoLOC_463448"), GREEN(L(far_state->situation == 8 ? "#autoLoc_6002164" : "#autoLoc_6002166")));
    }
    CHECK(fabs(number_in(pair("#autoLOC_463493")) - 300000.0) < 30.0);
    CHECK(fabs(number_in(pair("#autoLOC_463489")) - sqrt(9.80665 * 1.000341605 * 600000.0 * 600000.0 / 900000.0)) < 0.2);
    panel(KSPCORE_KB_APP_VESSEL_CREW);
    for (i = 0; i < (int)n_rows; ++i) CHECK(rows[i].kind != KSPCORE_KB_ROW_CREW);
    kspcore_confignode_release(root);
    focus(active()->name);
}

static void check_crew_panel(void) {
    struct member crew[8];
    const int n = aboard(crew);
    int i, found = 0;
    size_t k;
    panel(KSPCORE_KB_APP_VESSEL_CREW);
    for (k = 0; k < n_rows; ++k) {
        if (rows[k].kind != KSPCORE_KB_ROW_CREW) continue;
        for (i = 0; i < n; ++i)
            if (strcmp(rows[k].label, crew[i].name) == 0) break;
        CHECK(i < n);
        EQ(rows[k].extra, crew[i].trait);
        CHECK((int)rows[k].number == crew[i].level);
        CHECK(rows[k].value[0] != '\0' && rows[k].value[0] != '#' && strncmp(rows[k].icon, "kerbalicon_suit", 15) == 0);
        ++found;
    }
    CHECK(found == n);
}

struct planet {
    const char* name;
    double radius, gee, rotation, soi;
    const char *radius_text, *area, *mass, *mu, *gee_text, *escape, *soi_text;
    int time[3];
};

static void check_planet(const struct planet* b) {
    static const char* const kUnit[3] = {"#autoLOC_6002319", "#autoLOC_6002318", "#autoLOC_6002317"};
    const double mu = b->gee * 9.80665 * b->radius * b->radius, mass = mu / 6.67408e-11;
    char text[256];
    kspcore_kb_view v;
    int atmosphere = strcmp(b->name, "Kerbin") == 0;
    size_t i;
    (void)kUnit;
    focus(b->name);
    v = kb();
    CHECK(v.shown == 1 && v.target_type == KSPCORE_KB_BODY && v.vessel_id == 0 && v.body_id >= 0 && v.app_count == 3);
    CHECK(v.apps[0].id == KSPCORE_KB_APP_PLANET_INFO && v.apps[1].id == KSPCORE_KB_APP_PLANET_PARAMETERS &&
          v.apps[2].id == KSPCORE_KB_APP_PLANET_RESOURCES);
    EQ(v.apps[1].title, L("#autoLOC_900631"));
    CHECK(kspcore_kb_panel(sim, KSPCORE_KB_APP_VESSEL_INFO, &rows) == 0);

    panel(KSPCORE_KB_APP_PLANET_INFO);
    CHECK(n_rows == 2 && rows[1].kind == KSPCORE_KB_ROW_TEXT && strlen(rows[1].label) > 40 && rows[1].label[0] != '#');
    for (i = 0; i < strlen(b->name); ++i) text[i] = (char)(b->name[i] >= 'a' && b->name[i] <= 'z' ? b->name[i] - 32 : b->name[i]);
    text[i] = '\0';
    CHECK(strstr(rows[0].label, text) != NULL); /* "KERBIN", "THE MUN": the grammar of the name */

    panel(KSPCORE_KB_APP_PLANET_PARAMETERS);
    /* the expectations are in the table; the gravity numbers are derived from its radius and surface gravity */
    CHECK(fabs(atof(b->mu) - mu) < 0.001 * mu && fabs(atof(b->mass) - mass) < 0.001 * mass);
    CHECK(fabs(atof(b->area) - 4.0 * PI * b->radius * b->radius) < 0.001 * 4.0 * PI * b->radius * b->radius);
    CHECK(fabs(atof(b->escape) - sqrt(2.0 * mu / b->radius)) < 0.06);
    snprintf(text, sizeof text, " <color=#b8f4d1>%s %s</color>", b->radius_text, L("#autoLOC_7001405"));
    EQ(pair("#autoLOC_462417"), text);
    EQ(pair("#autoLOC_462420"), TEAL(join(b->area, " ", L("#autoLOC_7001402"))));
    EQ(pair("#autoLOC_462423"), TEAL(join(b->mass, " ", L("#autoLOC_7001403"))));
    EQ(pair("#autoLOC_462426"), TEAL(join(b->mu, " ", L("#autoLOC_7001404"))));
    EQ(pair("#autoLOC_462429"), TEAL(join(b->gee_text, " ", L("#autoLOC_7001413"))));
    EQ(pair("#autoLOC_462432"), TEAL(join(b->escape, L("#autoLOC_7001415"), "")));
    EQ(pair("#autoLOC_462438"), TEAL(join(b->soi_text, " ", L("#autoLOC_7001405"))));
    {
        const long s = (long)b->rotation;
        const int d = (int)(s / 21600), h = (int)(s % 21600 / 3600), m = (int)(s % 3600 / 60), sec = (int)(s % 60);
        printf("  rotation %s (%dd %dh %dm %ds)\n", pair("#autoLOC_462435"), d, h, m, sec);
        if (d > 0)
            CHECK(d == b->time[0] && h == b->time[1] && m == b->time[2]);
        else
            CHECK(h == b->time[0] && m == b->time[1] && sec == b->time[2]);
        CHECK(number_in(pair("#autoLOC_462435")) == b->time[0]);
    }
    EQ(pair("#autoLOC_462448"), TEAL(L(atmosphere ? "#autoLOC_439855" : "#autoLOC_439856")));
    CHECK(has_pair("#autoLOC_462453") == atmosphere);
    if (atmosphere) {
        EQ(pair("#autoLOC_462453"), TEAL(join("70,000", " ", L("#autoLOC_7001411"))));
        EQ(pair("#autoLOC_462456"), TEAL(join("1", " ", L("#autoLOC_7001419"))));
        EQ(pair("#autoLOC_462459"), TEAL(join("287", " ", L("#autoLOC_7001406")))); /* the home body's prefab value (core/src/celestial/kerbol_system_data.cpp) */
    }
}

static void check_resources(void) {
    size_t i, n = 0;
    double previous, total = 0.0;
    focus("Mun"); /* not surveyed: no list, the reason instead */
    panel(KSPCORE_KB_APP_PLANET_RESOURCES);
    CHECK(n_rows == 2 && has_row(KSPCORE_KB_ROW_TEXT, L("#autoLOC_462688")));
    focus("Kerbin");
    command(KSPCORE_CMD_KB_RESOURCE_TAB, 2, 0, 0, 0, NULL); /* the game has no atmospheric resource */
    panel(KSPCORE_KB_APP_PLANET_RESOURCES);
    CHECK(n_rows == 2 && has_row(KSPCORE_KB_ROW_TEXT, L("#autoLOC_462695")));
    command(KSPCORE_CMD_KB_RESOURCE_TAB, 0, 0, 0, 0, NULL);
    command(KSPCORE_CMD_KB_RESOURCE_SORT, 1, 0, 0, 0, NULL); /* by abundance, largest first */
    panel(KSPCORE_KB_APP_PLANET_RESOURCES);
    previous = 2.0;
    for (i = 1; i < n_rows; ++i)
        if (rows[i].kind == KSPCORE_KB_ROW_RESOURCE) {
            CHECK(rows[i].number > 0.0 && rows[i].number <= previous && fabs(atof(rows[i].value) - 100.0 * rows[i].number) < 0.051);
            CHECK(strchr(rows[i].value, '%') != NULL);
            previous = rows[i].number;
            total += rows[i].share;
            ++n;
        }
    CHECK(n > 0 && fabs(total - 1.0) < 1e-5);
    CHECK(!has_row(KSPCORE_KB_ROW_TEXT, L("#autoLOC_462688")));
    command(KSPCORE_CMD_KB_RESOURCE_SORT, 0, 1, 0, 0, NULL);
}

static void check_unowned(void) {
    kspcore_kb_view v;
    double ut, age, signal;
    char letter[2] = {0, 0}, text[64];
    static const char* const kSize[] = {"#autoLOC_184772", "#autoLOC_184774", "#autoLOC_184776", "#autoLOC_184778", "#autoLOC_184780"};
    focus(rock_name);
    v = kb();
    CHECK(v.shown == 1 && v.target_type == KSPCORE_KB_UNOWNED && v.vessel_id == rock_id);
    CHECK(v.app_count == 1 && v.apps[0].id == KSPCORE_KB_APP_UNOWNED_INFO);
    panel(KSPCORE_KB_APP_UNOWNED_INFO);
    ut = snap()->frame.ut;
    age = ut - rock_observed;
    CHECK(age > 0.0 && age < 60.0);
    EQ(rows[0].label, L("#autoLOC_6002224"));
    CHECK(has_row(KSPCORE_KB_ROW_SECTION, L("#autoLOC_463080")) && has_row(KSPCORE_KB_ROW_SECTION, L("#autoLOC_463099")));
    CHECK(has_row(KSPCORE_KB_ROW_PAIR, ""));
    snprintf(text, sizeof text, "%d%s", (int)age, L("#autoLOC_6002317"));
    EQ(pair("#autoLOC_5050038"), Lf("#autoLOC_463117", text));
    CHECK(rock_size >= 0 && rock_size < 5);
    letter[0] = (char)('A' + rock_size);
    EQ(pair("#autoLOC_900652"), GREEN(letter));
    CHECK(has_row(KSPCORE_KB_ROW_TEXT, GREEN(L("#autoLOC_6002225"))) && has_row(KSPCORE_KB_ROW_TEXT, L(kSize[rock_size])));
    signal = rock_lifetime / rock_reference * (1.0 - age / rock_lifetime); /* DiscoveryInfo.cs:221 */
    {
        size_t i;
        for (i = 0; i < n_rows && rows[i].kind != KSPCORE_KB_ROW_SIGNAL; ++i) {}
        CHECK(i < n_rows);
        printf("  signal %.7f, expected %.7f\n", rows[i].number, signal);
        CHECK(fabs(rows[i].number - signal) < 1e-5);
        EQ(rows[i].label, L("#autoLOC_900650"));
    }
}

/* a small rocket in orbit (the shuttle stays: its launch clamps would keep it "landed" wherever the save puts it) */
static void check_orbit_panel(const char* craft) {
    kspcore_confignode* root;
    int32_t id;
    double speed, altitude;
    CHECK(kspcore_game_exit_to_main_menu(sim) == 1);
    frames(1);
    CHECK(kspcore_scene_loaded(sim, KSPCORE_SCENE_MAINMENU) == 1);
    save_folder = "orbit";
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, save_folder) == 1);
    CHECK(kspcore_game_launch_craft(sim, craft, "LaunchPad") == 1);
    enter_flight();
    frames(30);
    CHECK(kspcore_game_quicksave(sim) == 1);
    id = active()->id;
    root = load_save("quicksave");
    put_into_orbit(vessel_node(root, id, NULL), 1, 800000.0, 0.0);
    { /* launched 100000 s ago: 4 days, 3:46:40 of Kerbin's calendar */
        kspcore_confignode* o = vessel_node(root, id, NULL);
        set_number(o, "lct", number(flight_state(root), "UT") - 100000.0);
        set_number(o, "met", 100000.0);
    }
    store_save(root, "orbit");
    kspcore_confignode_release(root);
    fly("orbit", 0);
    frames(20);
    {
        char mt[128];
        snprintf(mt, sizeof mt, "%s 0%s, 4%s, 03:46:40", L("#autoLOC_7003242"), L("#autoLOC_7003243"), L("#autoLOC_7003244"));
        EQ(clock_view().clock_text, mt);
        frames(200); /* the g-force of the load settles (it is a running mean) */
        printf("  max rails %d at %.0f m\n", clock_view().max_rails_index, active()->altitude);
        CHECK(clock_view().max_rails_index == 7); /* the periapsis clears the atmosphere: ORBIT_WARP_MAXRATE_MODE is PeAltitude by default */
    }
    command(KSPCORE_CMD_MAP_VIEW, 1, 0, 0, 0, NULL);
    frames(2);
    CHECK(kb().target_type == KSPCORE_KB_VESSEL);
    panel(KSPCORE_KB_APP_VESSEL_INFO);
    CHECK(has_row(KSPCORE_KB_ROW_SECTION, L("#autoLOC_463486")) && !has_row(KSPCORE_KB_ROW_SECTION, L("#autoLOC_463464")));
    speed = sqrt(9.80665 * 1.000341605 * 600000.0 * 600000.0 / 800000.0);
    altitude = 200000.0;
    CHECK(fabs(number_in(pair("#autoLOC_463489")) - speed) < 0.2);
    CHECK(fabs(number_in(pair("#autoLOC_463493")) - altitude) < 30.0);
    EQ(pair("#autoLOC_7003413"), GREEN(L("#autoLOC_7003285"))); /* nothing thrusts */
    EQ(pair("#autoLOC_7003414"), GREEN(L("#autoLOC_7003285")));
    CHECK(actions().edit_shown == 0);
}

int main(int argc, char** argv) {
    /* The game's published values: Kerbin 600 km, 1.00034 g (GM 3.5316e12), rotation 5h 59m 9.4s, SOI 84,159 km; the Mun 200 km,
     * 0.16606 g (GM 6.5138398e10), rotation 138984.38 s, SOI 2,429,559 m. */
    static const struct planet kKerbin = {"Kerbin", 600000.0, 1.000341605, 21549.425, 84159286.0, "600", "4.524E+12", "5.292E+22",
                                          "3.532E+12", "1.00034", "3431.0", "84,159", {5, 59, 9}};
    static const struct planet kMun = {"Mun", 200000.0, 0.166056868, 138984.38, 2429559.1, "200", "5.027E+11", "9.76E+20",
                                       "6.514E+10", "0.16606", "807.1", "2,430", {6, 2, 36}};
    kspcore_kb_view v;
    struct member crew[8];
    game_root = argv[1];
    start_game(argc, argv, "panels_setup");
    CHECK(argc >= 9);
    { /* a game with CommNet: the stations have to be there before it is made (made-up test stations, not game data) */
        static char stations[4096];
        FILE* f = fopen(argv[7], "rb");
        CHECK(f != NULL);
        stations[fread(stations, 1, sizeof stations - 1, f)] = '\0';
        fclose(f);
        CHECK(kspcore_commnet_set_stations(sim, stations) == 0);
        save_folder = "panels";
        CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, save_folder) == 1);
    }
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    enter_flight();
    frames(60);

    printf("clocks\n");
    check_clocks();
    v = kb();
    CHECK(v.shown == 0 && v.app_count == 0);
    CHECK(kspcore_kb_panel(sim, KSPCORE_KB_APP_VESSEL_INFO, &rows) == 0);
    printf("action groups\n");
    check_action_groups();
    printf("temperature switches\n");
    check_temperature_switches();
    printf("portraits\n");
    check_portraits(aboard(crew));

    printf("edited save\n");
    make_save(argv[6]);
    fly("test", 0);
    frames(60);
    printf("hot part\n");
    check_hot_part(hot_part);
    printf("portraits, four aboard\n");
    check_portraits(n_aboard);
    command(KSPCORE_CMD_MAP_VIEW, 1, 0, 0, 0, NULL);
    frames(5);
    printf("vessel panel\n");
    check_vessel_panel();
    printf("unloaded vessel\n");
    check_unloaded_panel();
    printf("crew panel\n");
    check_crew_panel();
    printf("planets\n");
    check_planet(&kKerbin);
    check_planet(&kMun);
    check_resources();
    printf("unowned object\n");
    check_unowned();
    command(KSPCORE_CMD_MAP_VIEW, 0, 0, 0, 0, NULL);
    CHECK(kb().shown == 0);
    printf("orbit\n");
    check_orbit_panel(argv[8]);

    kspcore_game_shutdown();
    printf("panels: all checks passed\n");
    return 0;
}
