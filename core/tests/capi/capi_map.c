/*
 * WP-UE-71: the map view's extras (kspcore_map.h) over scripted hosted flights.
 *
 * Where the expected values come from:
 *  - site nodes: the published places of the space center (-0.0972, -74.5577) and of the island runway (-1.52, -71.9);
 *  - waypoint: the latitude, longitude and name the test writes into the save's ScenarioCustomWaypoints node;
 *  - navigation: the game's own texts; the distance from the pad to the node worked out here on a 600 km sphere;
 *  - overlay: the survey the test writes into the save, the sizes of the game's RESOURCE_OVERLAY_CONFIGURATION.
 *
 *   capi_map <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft>
 */
#include "capi_followups_common.h"
#include "kspcore/kspcore_debug.h"
#include "kspcore/kspcore_map.h"

#define PI 3.14159265358979323846

static const char* L(const char* tag) {
    static char ring[4][512];
    static int at;
    const char* text = kspcore_game_localize(tag, NULL);
    char* out = ring[at = (at + 1) % 4];
    CHECK(text != NULL && text[0] != '#');
    snprintf(out, 512, "%s", text);
    return out;
}

static kspcore_map_view map_view(void) {
    kspcore_map_view v;
    memset(&v, 0, sizeof v);
    CHECK(kspcore_map_get_view(sim, &v) == 1);
    return v;
}

static const kspcore_map_node* node(const kspcore_map_view* v, int kind, const char* icon) {
    uint32_t i;
    for (i = 0; i < v->node_count; ++i)
        if (v->nodes[i].kind == kind && (icon == NULL || strcmp(v->nodes[i].icon, icon) == 0)) return &v->nodes[i];
    return NULL;
}

static void lat_lon(const double* position, double* lat, double* lon) {
    /* the view's positions are relative to the dominant body as the snapshot's vessels are: turn into its own axes */
    double fixed[3], world[3];
    const kspcore_snapshot_view* s = snap();
    uint32_t i;
    for (i = 0; i < s->body_count; ++i)
        if ((s->bodies[i].flags & KSPCORE_BODY_DOMINANT) != 0) {
            int k;
            for (k = 0; k < 3; ++k) world[k] = position[k] + s->bodies[i].position[k];
        }
    body_fixed(world, fixed);
    *lat = asin(fixed[1] / sqrt(fixed[0] * fixed[0] + fixed[1] * fixed[1] + fixed[2] * fixed[2])) * 180.0 / PI;
    *lon = atan2(fixed[2], fixed[0]) * 180.0 / PI;
}

static kspcore_map_menu menu(int kind, int id, double ut) {
    kspcore_map_menu m;
    memset(&m, 0, sizeof m);
    CHECK(kspcore_map_get_menu(sim, kind, id, ut, &m) == 1);
    return m;
}

static const kspcore_map_menu_entry* entry(const kspcore_map_menu* m, int command_kind) {
    uint32_t i;
    for (i = 0; i < m->entry_count; ++i)
        if (m->entries[i].command == command_kind) return &m->entries[i];
    return NULL;
}

static kspcore_nav_waypoint nav(void) {
    kspcore_nav_waypoint n;
    memset(&n, 0, sizeof n);
    CHECK(kspcore_map_nav_waypoint(sim, &n) == 1);
    return n;
}

static kspcore_overlay_view overlay(void) {
    kspcore_overlay_view o;
    memset(&o, 0, sizeof o);
    CHECK(kspcore_map_get_overlay(sim, &o) == 1);
    return o;
}

static size_t opaque(const kspcore_overlay_view* o) {
    size_t i, n = 0;
    for (i = 0; i < (size_t)o->width * (size_t)o->height; ++i) n += o->rgba[i * 4 + 3] != 0;
    return n;
}

static uint64_t hash(const kspcore_overlay_view* o) {
    uint64_t h = 0xcbf29ce484222325ull;
    size_t i;
    for (i = 0; i < (size_t)o->width * (size_t)o->height * 4; ++i) h = (h ^ o->rgba[i]) * 0x100000001b3ull;
    return h;
}

static void check_sites(void) {
    kspcore_map_view v = map_view();
    const kspcore_map_node* ksc = node(&v, KSPCORE_MAP_SITE_KSC, "ksc");
    const kspcore_map_node* island = node(&v, KSPCORE_MAP_SITE_LAUNCH, "runway");
    double lat, lon;
    printf("  %u nodes, %d sites\n", v.node_count, v.site_count);
    CHECK(ksc != NULL && island != NULL);
    /* the stock sites that need a visit and the expansion's are not there in a new game */
    CHECK(v.site_count == 2);
    CHECK(kspcore_view_map_filter_count(sim, 0x2000) == 2);
    CHECK(strcmp(ksc->caption, L("#autoLOC_8003001")) == 0);
    lat_lon(ksc->position, &lat, &lon);
    printf("  KSC at %.4f %.4f\n", lat, lon);
    CHECK(fabs(lat - -0.0972) < 0.01 && fabs(lon - -74.5577) < 0.05);
    lat_lon(island->position, &lat, &lon);
    printf("  %s at %.4f %.4f\n", island->caption, lat, lon);
    CHECK(fabs(lat - -1.52) < 0.05 && fabs(lon - -71.9) < 0.1);
}

static void check_navigation(void) {
    kspcore_map_view v = map_view();
    const kspcore_map_node* ksc = node(&v, KSPCORE_MAP_SITE_KSC, "ksc");
    kspcore_map_menu m = menu(KSPCORE_MAP_MENU_NODE, ksc->id, 0);
    const kspcore_map_menu_entry* e = entry(&m, KSPCORE_CMD_WAYPOINT_NAVIGATE);
    kspcore_nav_waypoint n = nav();
    int32_t id = ksc->id;
    double length;
    CHECK(m.entry_count == 1 && e != NULL && e->enabled && strcmp(e->label, L("#autoLOC_7003269")) == 0);
    CHECK(strcmp(m.header, L("#autoLOC_8003001")) == 0);
    CHECK(n.active == 0 && n.visible == 0);
    command(KSPCORE_CMD_WAYPOINT_NAVIGATE, id, 0, 0, 0, NULL);
    n = nav();
    length = sqrt(n.position[0] * n.position[0] + n.position[1] * n.position[1] + n.position[2] * n.position[2]);
    printf("  navigating %s: %.0f m, marker %.1f %.1f %.1f (%.2f) visible %d\n", n.name, n.distance, n.position[0], n.position[1], n.position[2],
           n.opacity, n.visible);
    CHECK(n.active == 1 && strcmp(n.icon, "ksc") == 0);
    CHECK(fabs(length - 112.0) < 0.1);              /* on the navball's sphere */
    CHECK(n.distance > 20.0 && n.distance < 5000.0); /* the pad is at the space center */
    CHECK(n.visible == (n.position[2] >= 2.0f));
    m = menu(KSPCORE_MAP_MENU_NODE, id, 0);
    CHECK(strcmp(entry(&m, KSPCORE_CMD_WAYPOINT_NAVIGATE)->label, L("#autoLOC_7003270")) == 0);
    command(KSPCORE_CMD_WAYPOINT_NAVIGATE, id, 0, 0, 0, NULL);
    CHECK(nav().active == 0);
}

/* a custom waypoint written into the save */
static void add_waypoint(void) {
    kspcore_confignode *root, *game, *s, *w;
    char path[1024];
    int i;
    CHECK(kspcore_game_quicksave(sim) == 1);
    snprintf(path, sizeof path, "%s/%s/mapped.sfs", saves_dir, save_folder);
    root = load_save("quicksave");
    game = kspcore_confignode_get_node(root, "GAME", 0);
    CHECK(game != NULL);
    for (i = 0; (s = kspcore_confignode_get_node(game, "SCENARIO", i)) != NULL; ++i) {
        const char* name = kspcore_confignode_get_value(s, "name", 0);
        if (name != NULL && strcmp(name, "ScenarioCustomWaypoints") == 0) break;
    }
    if (s == NULL) {
        s = kspcore_confignode_add_node(game, "SCENARIO");
        kspcore_confignode_add_value(s, "name", "ScenarioCustomWaypoints");
        kspcore_confignode_add_value(s, "scene", "7, 8, 5");
    }
    w = kspcore_confignode_add_node(s, "WAYPOINT");
    kspcore_confignode_add_value(w, "name", "Picnic");
    kspcore_confignode_add_value(w, "celestialName", "Kerbin");
    kspcore_confignode_add_value(w, "latitude", "1.25");
    kspcore_confignode_add_value(w, "longitude", "-72.5");
    kspcore_confignode_add_value(w, "navigationId", "0c1b2a39-4857-4675-9483-a2b1c0d9e8f7");
    kspcore_confignode_add_value(w, "icon", "custom");
    /* the survey of Kerbin, as ResourceScenario saves it (ResourceGameSettings.cs Save: PLANET_SCAN_DATA) */
    for (i = 0; (s = kspcore_confignode_get_node(game, "SCENARIO", i)) != NULL; ++i) {
        const char* name = kspcore_confignode_get_value(s, "name", 0);
        if (name != NULL && strcmp(name, "ResourceScenario") == 0) break;
    }
    if (s == NULL) {
        s = kspcore_confignode_add_node(game, "SCENARIO");
        kspcore_confignode_add_value(s, "name", "ResourceScenario");
        kspcore_confignode_add_value(s, "scene", "7, 5, 8");
    }
    w = kspcore_confignode_get_node(s, "RESOURCE_SETTINGS", 0);
    if (w == NULL) w = kspcore_confignode_add_node(s, "RESOURCE_SETTINGS");
    kspcore_confignode_add_value(kspcore_confignode_add_node(w, "PLANET_SCAN_DATA"), "PlanetId", "1");
    CHECK(kspcore_confignode_save(root, path) == 1);
    kspcore_confignode_release(root);
}

static void check_waypoint(void) {
    kspcore_map_view v = map_view();
    const kspcore_map_node* w = node(&v, KSPCORE_MAP_SITE_WAYPOINT, NULL);
    kspcore_map_menu m;
    double lat, lon;
    int32_t id;
    CHECK(w != NULL);
    printf("  waypoint \"%s\" custom %d navigatable %d occluded %d alpha %.2f cam %.0f %.0f %.0f\n", w->caption, w->custom, w->navigatable, w->occluded, w->color[3], snap()->camera.map_position[0], snap()->camera.map_position[1], snap()->camera.map_position[2]);
    CHECK(w->custom == 1 && strcmp(w->icon, "custom") == 0);
    CHECK(w->occluded ? w->caption[0] == '\0' : strstr(w->caption, "Picnic") != NULL); /* the caption only in sight (Waypoint.cs) */
    lat_lon(w->position, &lat, &lon);
    CHECK(fabs(lat - 1.25) < 0.01 && fabs(lon - -72.5) < 0.01);
    id = w->id;
    m = menu(KSPCORE_MAP_MENU_NODE, id, 0);
    CHECK(strstr(m.header, "Picnic") != NULL);
    CHECK(entry(&m, KSPCORE_CMD_WAYPOINT_DELETE) != NULL);
    command(KSPCORE_CMD_WAYPOINT_DELETE, id, 0, 0, 0, NULL);
    v = map_view();
    CHECK(node(&v, KSPCORE_MAP_SITE_WAYPOINT, NULL) == NULL);
}

static void check_overlay(int scanned) {
    kspcore_overlay_view o = overlay();
    uint64_t first;
    uint32_t revision;
    size_t whole;
    CHECK(o.active == 0 && o.rgba == NULL && o.scanned == scanned);
    n_seen = 0;
    command(KSPCORE_CMD_OVERLAY_SELECT, 0, 0, 0, 0, "Ore");
    o = overlay();
    if (!scanned) {
        CHECK(o.active == 0 && o.rgba == NULL); /* "... has not been scanned" */
        return;
    }
    CHECK(o.active == 1 && o.width == 512 && o.height == 256 && o.rgba != NULL);
    CHECK(strcmp(o.resource, "Ore") == 0 && o.body_id == 1 && o.style >= 1 && o.style <= 3 && o.cutoff == 0);
    whole = opaque(&o);
    first = hash(&o);
    revision = o.revision;
    printf("  overlay style %d: %llu of %d pixels, hash %016llx\n", o.style, (unsigned long long)whole, o.width * o.height, (unsigned long long)first);
    CHECK(whole > 1000);
    command(KSPCORE_CMD_OVERLAY_STYLE, 2, 0, 0, 0, NULL);
    o = overlay();
    CHECK(o.style == 2 && o.revision != revision && hash(&o) != first);
    command(KSPCORE_CMD_OVERLAY_COLOR, 3, 0, 0, 0, NULL);
    CHECK(overlay().color_mode == 3);
    command(KSPCORE_CMD_OVERLAY_CUTOFF, 100, 0, 0, 0, NULL);
    o = overlay();
    CHECK(o.cutoff == 100 && opaque(&o) < whole / 2);
    command(KSPCORE_CMD_OVERLAY_SELECT, 0, 0, 0, 0, "Ore"); /* the chosen one again: off */
    o = overlay();
    CHECK(o.active == 0 && o.rgba == NULL);
}

static void check_menus(void) {
    kspcore_map_menu m;
    const kspcore_map_menu_entry* warp;
    const char* text = NULL;
    double ut;
    CHECK(kspcore_console_execute(sim, "/setorbit Kerbin 700000 0 0 0 0 0 force", &text) == KSPCORE_CONSOLE_OK);
    frames(30);
    command(KSPCORE_CMD_MAP_VIEW, 1, 0, 0, 0, NULL);
    ut = snap()->frame.ut;
    m = menu(KSPCORE_MAP_MENU_PATCH, 0, ut + 600.0);
    warp = entry(&m, KSPCORE_CMD_MAP_WARP_TO);
    printf("  \"%s\": %u entries, warp \"%s\" to +%.0f s\n", m.header, m.entry_count, warp != NULL ? warp->label : "?", warp != NULL ? warp->d0 - ut : 0.0);
    CHECK(strncmp(m.header, "T ", 2) == 0);
    CHECK(entry(&m, KSPCORE_CMD_MANEUVER_ADD) != NULL && warp != NULL);
    CHECK(strcmp(warp->label, L("#autoLOC_465519")) == 0 && warp->d0 == ut + 600.0);
    m = menu(KSPCORE_MAP_MENU_BODY, 2, 0); /* the Mun */
    CHECK(entry(&m, KSPCORE_CMD_SET_TARGET_BODY) != NULL && entry(&m, KSPCORE_CMD_MAP_SET_TARGET) != NULL);
    command(KSPCORE_CMD_SET_TARGET_BODY, 2, 0, 0, 0, NULL);
    m = menu(KSPCORE_MAP_MENU_BODY, 2, 0);
    CHECK(entry(&m, KSPCORE_CMD_CLEAR_TARGET) != NULL && entry(&m, KSPCORE_CMD_SET_TARGET_BODY) == NULL);
    command(KSPCORE_CMD_CLEAR_TARGET, 0, 0, 0, 0, NULL);
    m = menu(KSPCORE_MAP_MENU_VESSEL, active()->id, 0);
    CHECK(m.entry_count == 0); /* the active vessel has no menu */
    command(KSPCORE_CMD_MAP_WARP_TO, 0, 0, ut + 600.0, 0, NULL);
    {
        int i;
        for (i = 0; i < 4000 && snap()->frame.ut < ut + 595.0; ++i) frames(1);
    }
    printf("  warped to +%.1f s\n", snap()->frame.ut - ut);
    CHECK(snap()->frame.ut > ut + 595.0 && snap()->frame.ut < ut + 700.0);
}

int main(int argc, char** argv) {
    start_game(argc, argv, "map");
    CHECK(kspcore_game_launch_craft(sim, argv[5], "LaunchPad") == 1);
    enter_flight();
    frames(60);
    printf("overlay of an unsurveyed body\n");
    command(KSPCORE_CMD_MAP_VIEW, 1, 0, 0, 0, NULL);
    frames(5);
    check_overlay(0);
    printf("site nodes\n");
    check_sites();
    printf("navigation\n");
    check_navigation();
    add_waypoint();
    fly("mapped", 0);
    frames(30);
    command(KSPCORE_CMD_MAP_VIEW, 1, 0, 0, 0, NULL);
    frames(5);
    printf("custom waypoint\n");
    check_waypoint();
    printf("overlay\n");
    check_overlay(1);
    printf("menus and warp\n");
    check_menus();
    printf("OK\n");
    kspcore_game_shutdown();
    return 0;
}
