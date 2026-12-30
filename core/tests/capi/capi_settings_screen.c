/*
 * WP-50b: the settings screen over the pure-C ABI, and what it changes in a hosted flight. Staging and full throttle are rebound
 * from Space and Z to K and J in KSP's binding dialog (the dialog listens to kspcore_input_frame, as to the game's frames); Kerbal X
 * is then launched: the old keys do nothing, the new ones light the engines and stage. settings.cfg goes to the path the shell gave
 * and nowhere else, and a second sim of the process, after the file has been read again, still has the new keys.
 */
#include "capi_followups_common.h"

#include "kspcore/kspcore_settings_screen.h"

#define KEY_Z 122
#define KEY_J 106
#define KEY_K 107

static uint32_t find_row(const char* setting) {
    const uint32_t n = kspcore_settings_screen_row_count(sim);
    uint32_t i;
    for (i = 0; i < n; ++i) {
        kspcore_settings_row r;
        memset(&r, 0, sizeof r);
        r.struct_size = sizeof r;
        CHECK(kspcore_settings_screen_row_get(sim, i, &r) == 1);
        if (strcmp(r.setting, setting) == 0) return i;
    }
    CHECK(0 && "no such row");
    return 0;
}

static kspcore_settings_row row(uint32_t i) {
    kspcore_settings_row r;
    memset(&r, 0, sizeof r);
    r.struct_size = sizeof r;
    CHECK(kspcore_settings_screen_row_get(sim, i, &r) == 1);
    return r;
}

static void open_screen(const char* cfg, int kind) {
    static const int32_t resolutions[] = {1280, 720, 1920, 1080};
    kspcore_settings_screen_params p;
    memset(&p, 0, sizeof p);
    p.struct_size = sizeof p;
    p.kind = kind;
    p.settings_cfg_path = cfg;
    p.resolutions = resolutions;
    p.resolution_count = 2;
    p.screen_width = 1280;
    p.screen_height = 720;
    CHECK(kspcore_settings_screen_open(sim, &p) == 1);
    CHECK(kspcore_settings_screen_open(sim, &p) == 0); /* one screen at a time */
}

static void show_all(void) {
    const uint32_t n = kspcore_settings_screen_page_count(sim);
    uint32_t i, j;
    for (i = 0; i < n; ++i) {
        kspcore_settings_page page;
        memset(&page, 0, sizeof page);
        page.struct_size = sizeof page;
        CHECK(kspcore_settings_screen_page_show(sim, i) == 1);
        CHECK(kspcore_settings_screen_page_get(sim, i, &page) == 1);
        CHECK(page.shown == 1 && page.row_count > 0 && page.tab_title[0] != '\0' && page.tab_title[0] != '#');
        printf("page %u: %s / %s, %s, %d sections, %d rows\n", i, page.tab_title, page.sub_tab_title, page.window, page.section_count,
               page.row_count);
        for (j = 0; j < (uint32_t)page.section_count; ++j) {
            kspcore_settings_section s;
            memset(&s, 0, sizeof s);
            s.struct_size = sizeof s;
            CHECK(kspcore_settings_screen_section_get(sim, i, j, &s) == 1);
            CHECK(s.title[0] != '#');
        }
        for (j = 0; j < (uint32_t)page.row_count; ++j) CHECK(kspcore_settings_screen_page_row(sim, i, j) >= 0);
    }
}

static void rebind(uint32_t i, int32_t key) {
    kspcore_input_frame in;
    kspcore_settings_binding b;
    CHECK(kspcore_settings_screen_bind_begin(sim, i, 0) == 1);
    memset(&b, 0, sizeof b);
    b.struct_size = sizeof b;
    CHECK(kspcore_settings_screen_bind_get(sim, &b) == 1);
    CHECK(b.active == 1 && b.axis_type == 0 && b.title[0] != '\0');
    memset(&in, 0, sizeof in);
    in.struct_size = sizeof in;
    in.keys_down = &key;
    in.keys_down_count = 1;
    in.keys_held = &key;
    in.keys_held_count = 1;
    CHECK(kspcore_settings_screen_bind_update(sim, &in) == 1);
    CHECK(kspcore_settings_screen_bind_accept(sim) == 1);
}

/* the primary key settings.cfg has in the node of a binding ('\0': no such node) */
static char saved_key(const char* path, const char* node) {
    static char bytes[1 << 17];
    char head[80];
    const char *at, *end, *key;
    FILE* f = fopen(path, "rb");
    size_t n;
    if (f == NULL) return 0;
    n = fread(bytes, 1, sizeof bytes - 1, f);
    fclose(f);
    bytes[n] = '\0';
    snprintf(head, sizeof head, "\n%s", node);
    for (at = strstr(bytes, head); at != NULL; at = strstr(at + 1, head)) {
        const char next = at[strlen(head)];
        if (next == '\r' || next == '\n') break;
    }
    if (at == NULL) return 0;
    end = strchr(at, '}');
    key = strstr(at, "primary = ");
    return key != NULL && end != NULL && key < end ? key[10] : 0;
}

static int exists(const char* path) {
    FILE* f = fopen(path, "rb");
    if (f == NULL) return 0;
    fclose(f);
    return 1;
}

int main(int argc, char** argv) {
    static char cfg[1024], in_root[1024];
    uint32_t staging, throttle;
    int current;

    if (argc < 6) {
        printf("usage: %s game_root data_dir reduced_model_dir saves_dir craft\n", argv[0]);
        return 2;
    }
    snprintf(cfg, sizeof cfg, "%s/../../shell_settings.cfg", argv[4]);
    snprintf(in_root, sizeof in_root, "%s/settings.cfg", argv[1]);
    remove(cfg);
    CHECK(!exists(in_root));
    CHECK(kspcore_settings_use_file(cfg) == 1); /* before the game: read at its start */
    start_game(argc, argv, "wp50b");

    open_screen(cfg, KSPCORE_SETTINGS_SCREEN_MAIN);
    show_all();
    staging = find_row("LAUNCH_STAGES");
    throttle = find_row("THROTTLE_FULL");
    printf("%s: %s; %s: %s\n", row(staging).title, row(staging).value_text, row(throttle).title, row(throttle).value_text);
    CHECK(strcmp(row(throttle).value_text, "Z") == 0);
    rebind(staging, KEY_K);
    rebind(throttle, KEY_J);
    CHECK(strcmp(row(staging).value_text, "K") == 0);
    CHECK(strcmp(row(throttle).value_text, "J") == 0);
    {
        int32_t a = -1, b = -1;
        CHECK(kspcore_settings_key_codes("THROTTLE_FULL", &a, &b) == 1 && a == KEY_Z); /* the dialog's copy is not the setting yet */
        CHECK(kspcore_settings_key_codes("NO_SUCH_KEY", &a, &b) == 0);
        CHECK(kspcore_settings_key_codes("MASTER_VOLUME", &a, &b) == 0);
    }
    CHECK(!exists(cfg)); /* nothing is written before apply */
    CHECK(kspcore_settings_screen_accept(sim) == 1);
    CHECK(kspcore_settings_screen_closed(sim) == 1);
    {
        int32_t a = -1, b = -1;
        CHECK(kspcore_settings_key_codes("THROTTLE_FULL", &a, &b) == 1 && a == KEY_J && b == 0);
        CHECK(kspcore_settings_key_codes("LAUNCH_STAGES", &a, &b) == 1 && a == KEY_K);
    }
    CHECK(kspcore_settings_screen_change_count(sim) > 0);
    CHECK(saved_key(cfg, "THROTTLE_FULL") == 'J' && saved_key(cfg, "LAUNCH_STAGES") == 'K');
    CHECK(kspcore_settings_screen_close(sim) == 1);

    /* the pause menu's model over the same settings */
    open_screen(cfg, KSPCORE_SETTINGS_SCREEN_MINI);
    CHECK(kspcore_settings_screen_row_count(sim) > 20);
    CHECK(kspcore_settings_screen_text_count(sim) == 4);
    CHECK(kspcore_settings_screen_cancel(sim) == 1);
    CHECK(kspcore_settings_screen_close(sim) == 1);

    n_seen = 0;
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    frames(1);
    enter_flight();
    frames(60);
    CHECK(kspcore_view_flight(sim)->throttle == 0.0f);
    tap(KEY_Z);
    CHECK(kspcore_view_flight(sim)->throttle == 0.0f); /* the old key */
    tap(KEY_J);
    CHECK(kspcore_view_flight(sim)->throttle == 1.0f);
    frames(60);
    current = kspcore_view_staging(sim)->current_stage;
    tap(KEY_SPACE);
    CHECK(kspcore_view_staging(sim)->current_stage == current);
    tap(KEY_K);
    CHECK(kspcore_view_staging(sim)->current_stage == current - 1);
    printf("flight: J opened the throttle, K staged %d -> %d\n", current, current - 1);

    /* a new game of the process reads the shell's file again */
    kspcore_sim_destroy(sim);
    sim = kspcore_sim_create();
    CHECK(sim != NULL);
    CHECK(kspcore_game_new(sim, KSPCORE_MODE_SANDBOX, "wp50b2") == 1);
    open_screen(cfg, KSPCORE_SETTINGS_SCREEN_MAIN);
    show_all();
    CHECK(strcmp(row(find_row("LAUNCH_STAGES")).value_text, "K") == 0);
    CHECK(kspcore_settings_screen_reset(sim) == 1);
    CHECK(saved_key(cfg, "THROTTLE_FULL") == 'Z' && saved_key(cfg, "LAUNCH_STAGES") == 'S'); /* "Space" */
    CHECK(!exists(in_root));
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("PASS\n");
    return 0;
}
