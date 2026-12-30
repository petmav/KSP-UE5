/*
 * WP-UE-02e item 2: two stock docking ports (the inline Clamp-O-Tron of the stock Aeris 4A, the one port whose model the repository has:
 * data/aero_models/dockingPortLateral__dockingPortInline.mu) through the C ABI, in a 200 km orbit:
 *   - the craft flown is the stock Aeris 4A's port with everything hanging from it (the port's top side is then free), with a
 *     probeCoreOcto.v2 block of the stock "ComSat Lx" added so that the vessel can be commanded (the craft is written at run time);
 *   - on the pad the port is Disabled behind its cover; its "Toggle" event opens it and the port is Ready;
 *   - a second copy of that vessel (other ids, turned by half a turn) 0.2 m off the port's face: the ports' own pull docks them: one vessel,
 *     the dominant one's name, id and focus (Vessel.cs GetDominantVessel), the states "Docked (docker)" / "Docked (dockee)";
 *   - "Undock" splits them again: two vessels with the names and types they had (DockedVesselInfo).
 * Expected values come from the saves' PART and RESOURCE nodes before each step and from the rules above, not from what the port reports
 * after it.
 *
 *   capi_docking <game_root> <data_dir> <reduced_model_dir> <saves_dir> <craft> <probe_craft>
 */
#include "capi_followups_common.h"
#include "capi_craft.h"

#define PI 3.14159265358979323846

/* ---- totals of a save -------------------------------------------------------------------------------------------------------- */

typedef struct totals {
    int vessels, parts;
    double part_mass, liquid, oxidizer, electric, mono;
} totals;

static void add_vessel(totals* t, const kspcore_confignode* v) {
    const kspcore_confignode* p;
    int i;
    ++t->vessels;
    for (i = 0; (p = kspcore_confignode_get_node(v, "PART", i)) != NULL; ++i) {
        ++t->parts;
        t->part_mass += number(p, "mass");
    }
    t->liquid += resource_total(v, "LiquidFuel");
    t->oxidizer += resource_total(v, "Oxidizer");
    t->electric += resource_total(v, "ElectricCharge");
    t->mono += resource_total(v, "MonoPropellant");
}

static totals totals_of(const char* file) {
    totals t;
    kspcore_confignode* root = load_save(file);
    const kspcore_confignode* state = flight_state(root);
    const kspcore_confignode* v;
    int i;
    memset(&t, 0, sizeof t);
    for (i = 0; (v = kspcore_confignode_get_node(state, "VESSEL", i)) != NULL; ++i)
        if (strcmp(text_of(v, "type"), "SpaceObject") != 0) add_vessel(&t, v); /* craft only (capi_craft.h) */
    kspcore_confignode_release(root);
    printf("%s: %d vessels, %d parts, part mass %.6f t, LF %.3f Ox %.3f EC %.3f MP %.3f\n", file, t.vessels, t.parts, t.part_mass, t.liquid,
           t.oxidizer, t.electric, t.mono);
    return t;
}

/* ---- the docking ports ------------------------------------------------------------------------------------------------------- */

/* the MODULE ModuleDockingNode of the PART node, or NULL */
static kspcore_confignode* docking_module(const kspcore_confignode* part) {
    kspcore_confignode* m;
    int i;
    for (i = 0; (m = kspcore_confignode_get_node(part, "MODULE", i)) != NULL; ++i)
        if (strcmp(text_of(m, "name"), "ModuleDockingNode") == 0) return m;
    return NULL;
}

typedef struct port {
    uint32_t id; /* flightID */
    int32_t vessel_id;
    char state[64];
} port;

/* the docking ports of a save, in file order */
static int ports_of(const char* file, port* out, int capacity) {
    kspcore_confignode* root = load_save(file);
    const kspcore_confignode* state = flight_state(root);
    const kspcore_confignode *v, *p, *m;
    int i, j, n = 0;
    for (i = 0; (v = kspcore_confignode_get_node(state, "VESSEL", i)) != NULL; ++i)
        for (j = 0; (p = kspcore_confignode_get_node(v, "PART", j)) != NULL; ++j) {
            if ((m = docking_module(p)) == NULL) continue;
            CHECK(n < capacity);
            out[n].id = (uint32_t)strtoul(text_of(p, "uid"), NULL, 10);
            out[n].vessel_id = (int32_t)(uint32_t)strtoul(text_of(v, "persistentId"), NULL, 10);
            snprintf(out[n].state, sizeof out[n].state, "%s", text_of(m, "state"));
            printf("  %s: port %u of vessel '%s': %s\n", file, out[n].id, text_of(v, "name"), out[n].state);
            ++n;
        }
    kspcore_confignode_release(root);
    return n;
}

static int has_button(uint32_t part_id, const char* name) {
    kspcore_part_window_item items[64];
    const size_t count = kspcore_part_window(sim, part_id, items, 64);
    size_t i;
    for (i = 0; i < count && i < 64; ++i)
        if (items[i].kind == KSPCORE_PART_ITEM_EVENT && strcmp(items[i].name, name) == 0) return 1;
    return 0;
}

static const kspcore_part_state* part_state(uint32_t id) {
    const kspcore_snapshot_view* s = snap();
    uint32_t i;
    for (i = 0; i < s->part_count; ++i)
        if (s->parts[i].id == id) return &s->parts[i];
    CHECK(0 && "no such part");
    return NULL;
}

static double dot3(const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static void normalize3(double* a) {
    const double n = sqrt(dot3(a, a));
    a[0] /= n, a[1] /= n, a[2] /= n;
}

/* the world vector `v` at the point `at` (both relative to the body) in the body's axes */
static void body_fixed_vector(const double* at, const double* v, double* out) {
    double a[3], b[3], to[3];
    int i;
    for (i = 0; i < 3; ++i) to[i] = at[i] + v[i];
    body_fixed(at, a);
    body_fixed(to, b);
    for (i = 0; i < 3; ++i) out[i] = b[i] - a[i];
}

/* a deep copy of the values and nodes of `from` into `to` */
static void copy_node(kspcore_confignode* to, const kspcore_confignode* from) {
    int i;
    for (i = 0; i < kspcore_confignode_value_count(from); ++i)
        kspcore_confignode_add_value(to, kspcore_confignode_value_name(from, i), kspcore_confignode_value_at(from, i));
    for (i = 0; i < kspcore_confignode_node_count(from); ++i) {
        kspcore_confignode* c = kspcore_confignode_child_at(from, i);
        kspcore_confignode* d = kspcore_confignode_add_node(to, kspcore_confignode_name(c));
        copy_node(d, c);
        kspcore_confignode_release(d);
        kspcore_confignode_release(c);
    }
}

/* q * v (x, y, z, w) */
static void rotate(const float* q, double x, double y, double z, double* out) {
    const double qx = q[0], qy = q[1], qz = q[2], qw = q[3];
    const double tx = 2.0 * (qy * z - qz * y), ty = 2.0 * (qz * x - qx * z), tz = 2.0 * (qx * y - qy * x);
    out[0] = x + qw * tx + (qy * tz - qz * ty);
    out[1] = y + qw * ty + (qz * tx - qx * tz);
    out[2] = z + qw * tz + (qx * ty - qy * tx);
}

static void add_to_number(kspcore_confignode* node, const char* name, uint32_t add) {
    char value[32];
    snprintf(value, sizeof value, "%u", (unsigned)((uint32_t)strtoul(text_of(node, name), NULL, 10) + add));
    set_value(node, name, value);
}

/*
 * The stock craft's port and everything hanging from it, written as a craft with the port as its root: the PART blocks reachable from the
 * port through their `link =` lines, the port's `attN = top` (its parent's side) left out. Every other line is the stock file's.
 */
static void write_port_subtree(const char* craft, const char* probe_craft, const char* out_path) {
    static char text[4 * 1024 * 1024];
    static char probe[4 * 1024 * 1024];
    char* core_begin;
    char* core_end;
    char core_name[96], parent_name[96], parent_pos[160];
    int parent = -1;
    char* part[256];
    char names[256][96];
    int keep[256], queue[256];
    int n = 0, i, head = 0, tail = 0, port = -1;
    size_t length;
    char* at;
    FILE* f = fopen(craft, "rb");
    CHECK(f != NULL);
    length = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    CHECK(length > 0 && length < sizeof text - 1);
    text[length] = 0;
    for (at = strstr(text, "\nPART"); at != NULL; at = strstr(at + 1, "\nPART")) {
        const char* name;
        if (at[5] != '\r' && at[5] != '\n') continue;
        CHECK(n < 256);
        part[n] = at + 1;
        name = strstr(at, "part = ");
        CHECK(name != NULL && sscanf(name + 7, "%95s", names[n]) == 1);
        if (strncmp(names[n], "dockingPort", 11) == 0) port = n;
        keep[n] = 0;
        ++n;
    }
    CHECK(port >= 0);
    keep[port] = 1, queue[tail++] = port;
    while (head < tail) {
        const int p = queue[head++];
        const char* end = p + 1 < n ? part[p + 1] : text + length;
        for (at = strstr(part[p], "link = "); at != NULL && at < end; at = strstr(at + 1, "link = ")) {
            char child_name[96];
            CHECK(sscanf(at + 7, "%95s", child_name) == 1);
            for (i = 0; i < n; ++i)
                if (!keep[i] && strcmp(names[i], child_name) == 0) keep[i] = 1, queue[tail++] = i;
        }
    }
    /* the probe core: its PART block of the other stock craft, attached here to the port's first child */
    f = fopen(probe_craft, "rb");
    CHECK(f != NULL);
    length = fread(probe, 1, sizeof probe - 1, f);
    fclose(f);
    probe[length] = 0;
    core_begin = strstr(probe, "part = probeCoreOcto.v2_");
    CHECK(core_begin != NULL && sscanf(core_begin + 7, "%95s", core_name) == 1);
    while (core_begin > probe && strncmp(core_begin, "PART", 4) != 0) --core_begin;
    core_end = strstr(core_begin + 4, "\nPART");
    CHECK(core_end != NULL);
    ++core_end;
    parent = queue[1];
    snprintf(parent_name, sizeof parent_name, "%s", names[parent]);
    {
        const char* pos = strstr(part[parent], "pos = ");
        CHECK(pos != NULL && sscanf(pos + 6, "%159[^\r\n]", parent_pos) == 1);
    }
    length = strlen(text);
    f = fopen(out_path, "wb");
    CHECK(f != NULL);
    fwrite(text, 1, (size_t)(part[0] - text), f);
    for (i = 0; i < tail; ++i) { /* breadth first: a parent before its children, the port first */
        const int p = queue[i];
        const char* end = p + 1 < n ? part[p + 1] : text + length;
        const char* line = part[p];
        while (line < end) {
            const char* next = (const char*)memchr(line, '\n', (size_t)(end - line));
            const size_t l = next != NULL ? (size_t)(next - line) + 1 : (size_t)(end - line);
            const char* body = line + strspn(line, " \t");
            if (p != port || strncmp(body, "attN = top,", 11) != 0) fwrite(line, 1, l, f);
            if (p == parent && strncmp(body, "part = ", 7) == 0) fprintf(f, "\tlink = %s\r\n", core_name);
            line += l;
        }
    }
    {
        const char* line = core_begin;
        while (line < core_end) {
            const char* next = (const char*)memchr(line, '\n', (size_t)(core_end - line));
            const size_t l = next != NULL ? (size_t)(next - line) + 1 : (size_t)(core_end - line);
            const char* body = line + strspn(line, " \t");
            if (strncmp(body, "pos = ", 6) == 0) fprintf(f, "\tpos = %s\r\n", parent_pos);
            else if (strncmp(body, "attN = ", 7) != 0 && strncmp(body, "srfN = ", 7) != 0 && strncmp(body, "link = ", 7) != 0 &&
                     strncmp(body, "sym = ", 6) != 0)
                fwrite(line, 1, l, f);
            if (strncmp(body, "part = ", 7) == 0) fprintf(f, "\tsrfN = srfAttach,%s\r\n", parent_name);
            line += l;
        }
    }
    fclose(f);
    printf("%s: %d of %d parts hang from the port\n", craft, tail, n);
}

#define COPY_ID 1000003u
/* The inline port docks sideways: the transform "dockingNode" of its model (data/aero_models/dockingPortLateral__dockingPortInline.mu,
 * origin in data/aero_models/MANIFEST.json) sits 0.6812 m from the part's origin along the part's -z, looking the same way */
#define PORT_NODE 0.6812

int main(int argc, char** argv) {
    kspcore_confignode* root;
    kspcore_confignode* v;
    totals whole, pair, docked, undocked;
    port ports[8];
    int32_t a_id, b_id;
    uint32_t port_a, port_b;
    double com_a[3], x_root[3], offset[3], e1[3], e1b[3], e2[3];
    char subtree[1024];
    int n, i, a_index, dock_frames, parts;

    start_game(argc, argv, "dock");
    snprintf(subtree, sizeof subtree, "%s/aeris_port_subtree.craft", argv[4]);
    CHECK(argc > 6);
    write_port_subtree(argv[5], argv[6], subtree);

    /* ---- the pad: the port's cover is closed, its state machine Disabled (ModuleDockingNode.cs on_disable) ------------------- */
    CHECK(kspcore_game_launch_craft(sim, subtree, "LaunchPad") == 1);
    enter_flight();
    frames(60);
    save("closed");
    CHECK(ports_of("closed", ports, 8) == 1);
    CHECK(strcmp(ports[0].state, "Disabled") == 0);
    port_a = ports[0].id;
    parts = (int)active()->part_count;
    CHECK(has_button(port_a, "Toggle"));
    command(KSPCORE_CMD_PART_EVENT, (int)port_a, 0, 0.0, 0.0, "Toggle");
    frames(600);
    CHECK(kspcore_game_quicksave(sim) == 1);
    CHECK(ports_of("quicksave", ports, 8) == 1);
    CHECK(strcmp(ports[0].state, "Ready") == 0);
    a_id = active()->id;
    root = load_save("quicksave");
    put_into_orbit(vessel_node(root, a_id, NULL), 1, 800000.0, 0.0);
    store_save(root, "orbit");
    kspcore_confignode_release(root);

    fly("orbit", -1);
    frames(10);
    CHECK(craft_in(snap()) == 1 && active()->id == a_id && (int)active()->part_count == parts);
    save("whole");
    whole = totals_of("whole");
    CHECK(whole.vessels == 1 && whole.parts == parts);

    /* ---- the port's pose -------------------------------------------------------------------------------------------------------- */
    fly("orbit", -1);
    frames(10); /* the centre of mass is the physics step's */
    {
        const kspcore_part_state* p = part_state(port_a);
        const float* r = active()->root_rotation;
        const float inverse[4] = {-r[0], -r[1], -r[2], r[3]};
        double f[3], x[3], to_com[3], v_offset[3], along;
        rotate(p->rotation, 0.0, 0.0, -1.0, f);
        rotate(p->rotation, 1.0, 0.0, 0.0, x);
        rotate(inverse, x[0], x[1], x[2], x_root);
        for (i = 0; i < 3; ++i) to_com[i] = active()->com[i] - p->position[i];
        along = to_com[0] * x[0] + to_com[1] * x[1] + to_com[2] * x[2];
        /* B is A turned by half a turn about the port's x axis, its port face 0.2 m off A's:
           com(B) - com(A) = (2 node + gap) f + R(com(A) - port) - (com(A) - port) */
        for (i = 0; i < 3; ++i) v_offset[i] = (2.0 * PORT_NODE + 0.45) * f[i] + 2.0 * along * x[i] - 2.0 * to_com[i];
        body_fixed_vector(active()->com, v_offset, offset);
    }
    /* the orbit plane's axes at mean anomaly 0, in the body's axes: radial, along track, north */
    body_fixed(active()->com, com_a);
    for (i = 0; i < 3; ++i) e1[i] = com_a[i];
    normalize3(e1);
    root = load_save("orbit");
    put_into_orbit(vessel_node(root, a_id, NULL), 1, 800000.0, 0.01);
    store_save(root, "probe");
    kspcore_confignode_release(root);
    fly("probe", -1);
    frames(10); /* as for the pose above, so the two directions differ by the 0.01 rad alone */
    body_fixed(active()->com, e1b);
    normalize3(e1b);
    for (i = 0; i < 3; ++i) e2[i] = e1b[i] - e1[i] * dot3(e1, e1b);
    normalize3(e2);

    /* ---- two ports face to face ------------------------------------------------------------------------------------------------- */
    root = load_save("orbit");
    v = vessel_node(root, a_id, &a_index);
    put_into_orbit(v, 1, 800000.0, 0.0);
    set_value(v, "name", "Alpha");
    set_value(v, "type", "Probe");
    port_b = port_a + COPY_ID;
    b_id = (int32_t)((uint32_t)a_id + COPY_ID);
    {
        kspcore_confignode* state = flight_state(root);
        kspcore_confignode* copy = kspcore_confignode_add_node(state, "VESSEL");
        const kspcore_confignode* p;
        char pid[64];
        int j;
        CHECK(copy != NULL);
        copy_node(copy, v);
        set_value(copy, "name", "Beta");
        set_value(copy, "type", "Debris");
        add_to_number(copy, "persistentId", COPY_ID);
        snprintf(pid, sizeof pid, "%s", text_of(copy, "pid"));
        pid[0] = pid[0] == '0' ? '1' : '0';
        set_value(copy, "pid", pid);
        for (j = 0; (p = kspcore_confignode_get_node(copy, "PART", j)) != NULL; ++j) {
            add_to_number((kspcore_confignode*)p, "uid", COPY_ID);
            add_to_number((kspcore_confignode*)p, "persistentId", COPY_ID);
        }
        /* a circular orbit through the wanted position: the radial part in SMA, along track and north in the angles */
        {
            const double r = 800000.0;
            const double radial = dot3(offset, e1), along = dot3(offset, e2);
            double rest[3], north[3];
            double n_along;
            kspcore_confignode* o;
            north[0] = e1[1] * e2[2] - e1[2] * e2[1];
            north[1] = e1[2] * e2[0] - e1[0] * e2[2];
            north[2] = e1[0] * e2[1] - e1[1] * e2[0];
            if (north[1] < 0.0)
                for (i = 0; i < 3; ++i) north[i] = -north[i];
            for (i = 0; i < 3; ++i) rest[i] = offset[i] - radial * e1[i] - along * e2[i];
            n_along = dot3(rest, north);
            put_into_orbit(copy, 1, r + radial, 0.0);
            o = child(copy, "ORBIT", 0);
            set_number(o, "INC", fabs(n_along) / r * 180.0 / PI);
            set_number(o, "LAN", along / r * 180.0 / PI - (n_along >= 0.0 ? 90.0 : -90.0));
            set_number(o, "MNA", n_along >= 0.0 ? PI / 2.0 : -PI / 2.0);
            printf("approach: radial %.4f m, along %.4f m, north %.4f m\n", radial, along, n_along);
        }
        /* the half turn about the port's x axis, in the vessel's own axes: rot * (x, 0) */
        {
            double q[4], b[4] = {x_root[0], x_root[1], x_root[2], 0.0}, out[4];
            char text[160];
            CHECK(sscanf(text_of(copy, "rot"), "%lf,%lf,%lf,%lf", &q[0], &q[1], &q[2], &q[3]) == 4);
            out[0] = q[3] * b[0] + q[0] * b[3] + q[1] * b[2] - q[2] * b[1];
            out[1] = q[3] * b[1] - q[0] * b[2] + q[1] * b[3] + q[2] * b[0];
            out[2] = q[3] * b[2] + q[0] * b[1] - q[1] * b[0] + q[2] * b[3];
            out[3] = q[3] * b[3] - q[0] * b[0] - q[1] * b[1] - q[2] * b[2];
            snprintf(text, sizeof text, "%.9g,%.9g,%.9g,%.9g", out[0], out[1], out[2], out[3]);
            set_value(copy, "rot", text);
        }
        kspcore_confignode_release(copy);
    }
    store_save(root, "approach");
    kspcore_confignode_release(root);
    pair = totals_of("approach");
    CHECK(pair.vessels == 2);

    fly("approach", a_index);
    frames(5); /* the other vessel loads */
    CHECK(active()->id == a_id && craft_in(snap()) == 2);
    CHECK(part_state(port_b)->vessel_id == b_id);
    for (dock_frames = 0; dock_frames < 1500 && part_state(port_a)->vessel_id != part_state(port_b)->vessel_id; ++dock_frames) frames(1);
    printf("docked after %d frames\n", dock_frames);
    CHECK(part_state(port_a)->vessel_id == part_state(port_b)->vessel_id);
    frames(30);
    /* Vessel.GetDominantVessel: Probe beats Debris, so Alpha keeps its name and id, and has the focus */
    CHECK(active()->id == a_id && strcmp(active()->name, "Alpha") == 0);
    save("docked");
    docked = totals_of("docked");
    CHECK(docked.vessels == 1 && docked.parts == pair.parts && fabs(docked.part_mass - pair.part_mass) < 1e-4);
    CHECK(fabs(docked.liquid - pair.liquid) < 1e-6 && fabs(docked.mono - pair.mono) < 1e-6);
    CHECK(ports_of("docked", ports, 8) == 2);
    {
        int docker = 0, dockee = 0;
        uint32_t docker_id = 0;
        for (i = 0; i < 2; ++i) {
            if (strcmp(ports[i].state, "Docked (docker)") == 0) ++docker, docker_id = ports[i].id;
            if (strcmp(ports[i].state, "Docked (dockee)") == 0) ++dockee;
        }
        CHECK(docker == 1 && dockee == 1);
        CHECK(has_button(docker_id, "Undock"));

        /* ---- "Undock" ------------------------------------------------------------------------------------------------------------ */
        command(KSPCORE_CMD_PART_EVENT, (int)docker_id, 0, 0.0, 0.0, "Undock");
    }
    frames(5);
    CHECK(part_state(port_a)->vessel_id != part_state(port_b)->vessel_id);
    save("undocked");
    undocked = totals_of("undocked");
    CHECK(undocked.vessels == 2 && undocked.parts == pair.parts && fabs(undocked.part_mass - pair.part_mass) < 1e-4);
    CHECK(fabs(undocked.liquid - pair.liquid) < 1e-6 && fabs(undocked.mono - pair.mono) < 1e-6);
    root = load_save("undocked");
    {
        const kspcore_confignode* state = flight_state(root);
        const kspcore_confignode* p;
        int alpha = 0, beta = 0, j;
        for (j = 0; (p = kspcore_confignode_get_node(state, "VESSEL", j)) != NULL; ++j) {
            printf("undocked: '%s' %s\n", text_of(p, "name"), text_of(p, "type"));
            alpha += strcmp(text_of(p, "name"), "Alpha") == 0 && strcmp(text_of(p, "type"), "Probe") == 0;
            /* Beta was Debris; Part.Undock gives a type up to Unknown the highest of its parts' types (Part.cs:3307-3322), and it
             * carries a probe core */
            beta += strcmp(text_of(p, "name"), "Beta") == 0 && strcmp(text_of(p, "type"), "Probe") == 0;
        }
        CHECK(alpha == 1 && beta == 1);
    }
    kspcore_confignode_release(root);
    CHECK(ports_of("undocked", ports, 8) == 2);
    for (i = 0; i < 2; ++i) CHECK(strncmp(ports[i].state, "Docked", 6) != 0);

    /* ---- the other vessel's port as the target (ModuleDockingNode.cs:1252-1265, :1862, :1868; WP-FIX-20): its menu changes, the target is its vessel; leaving the
     * flight with the port targeted leaves nothing behind that the next flight would read */
    {
        const uint32_t other = part_state(port_b)->vessel_id != active()->id ? port_b : port_a;
        const int32_t other_vessel = part_state(other)->vessel_id;
        CHECK(kspcore_view_target(sim)->target_vessel_id == 0);
        CHECK(has_button(other, "SetAsTarget") && !has_button(other, "UnsetTarget"));
        command(KSPCORE_CMD_PART_EVENT, (int)other, 0, 0.0, 0.0, "SetAsTarget");
        frames(2);
        CHECK(kspcore_view_target(sim)->target_vessel_id == other_vessel);
        CHECK(!has_button(other, "SetAsTarget") && has_button(other, "UnsetTarget"));
        command(KSPCORE_CMD_PART_EVENT, (int)other, 0, 0.0, 0.0, "UnsetTarget");
        frames(2);
        CHECK(kspcore_view_target(sim)->target_vessel_id == 0);
        CHECK(has_button(other, "SetAsTarget") && !has_button(other, "UnsetTarget"));
        command(KSPCORE_CMD_PART_EVENT, (int)other, 0, 0.0, 0.0, "SetAsTarget");
        frames(2);
        CHECK(kspcore_view_target(sim)->target_vessel_id == other_vessel);
        fly("undocked", -1);
        frames(20);
        CHECK(craft_in(snap()) == 2);
    }

    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("capi_docking: ok\n");
    return 0;
}
