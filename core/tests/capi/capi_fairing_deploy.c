/*
 * WP-FIX-26: the panels of a deployed fairing leave as KSP's code makes them leave. Two stock craft (ComSat Lx: two halves per section; Z-MAP Satellite Launch
 * Kit: a clamshell with struts inside) on the pad and in orbit, the first also climbing through the air at 300 m/s (the second has launch clamps), with their own
 * ejection force and with others.
 *
 * What is expected comes from the C# and the save's cross sections, not from the simulation:
 *   mass     FairingPanel.cs:624 GetArea times UnitAreaMass (0.01 t/m^2, fairingSize1.cfg); a clamshell half is the sum of its panels
 *   speed    ModuleProceduralFairing.cs:1765: ejectionForce (kN; a clamshell's per tonne) for ONE physics step, outward: F * 0.02 / m
 *   the air  FlightIntegrator.cs:747: from the next step on, 0.0005 * 4 (Physics.cfg DRAG_PSEUDOREYNOLDS at rest) * density * 8 (DRAG_MULTIPLIER) * v^2 kN
 *            against the motion, one explicit step at a time. On the pad that turns ComSat Lx' lower halves round for a step and throws the light ones away.
 *   the end  physicalObject.cs: gone beyond 1000 m
 * The craft gets no push (JettisonPanels puts the force on the panels only) and loses no part.
 *
 *   capi_fairing_deploy <game_root> <data_dir> <work dir> <saves_dir> <harness/inputs>
 */
#include "capi_followups_common.h"
#include "capi_mu_writer.h"
#include "kspcore/kspcore_fairing.h"
#include "kspcore/kspcore_fx.h"

#define DT 0.02
#define UNIT_AREA_MASS 0.01 /* fairingSize1.cfg UnitAreaMass */
#define NOSE_TIP 0.7        /* noseTip */
#define PIVOT 0.17          /* pivot */
#define N_ARCS 2            /* nArcs of both craft */
#define MAX_ANGULAR_VELOCITY 50.0 /* rad/s, PhysicsGlobals.maxAngularVelocity */
#define PI 3.14159265358979323846

static int failures;

static int expect(int ok, const char* what, double got, double low, double high) {
    if (!ok) {
        printf("    WRONG: %s is %.4f, expected %.4f to %.4f\n", what, got, low, high);
        ++failures;
    }
    return ok;
}
static int between(const char* what, double got, double low, double high) { return expect(got >= low && got <= high, what, got, low, high); }

/* ---- the strut ---------------------------------------------------------------------------------------------------------------- */

/* The mirror has no model of the strut. This one has the objects CModuleLinkedMesh looks for and the spheres of strutConnector/model.mu: its far end stands
 * 1.1 m beside the strut, in the shell's way, until the module puts it to the target. */
static void sphere(double r) { i32(26), flag(0), f32(r), vec(0.0, 0.0, 0.0); }
static void write_models(const char* dir) {
    char path[1024];
    FILE* f;
    MAKE_DIR(dir);
    snprintf(path, sizeof path, "%s/strut.mu", dir);
    CHECK((mu = fopen(path, "wb")) != NULL);
    i32(76543), i32(5), str("kspcore strut test");
    node("strutConnector", 0.0, 0.0, 0.0);
    child_begin(), node("obj_mainAnchor", 0.0, 0.0, 0.0);
    child_begin(), node("node_collider", 0.0, 0.0, 0.0), sphere(0.08), child_end();
    child_end();
    child_begin(), node("obj_targetAnchor", -0.9781, 0.4597, 0.0);
    child_begin(), node("obj_targetCollider", 0.0167, 0.0, 0.0), sphere(0.08), child_end();
    child_end();
    child_begin(), node("obj_strut", 0.0, 0.0, 0.0), child_end();
    fclose(mu);
    snprintf(path, sizeof path, "%s/mucollider_reference.json", dir);
    CHECK((f = fopen(path, "wb")) != NULL);
    fprintf(f, "{\"parts\": {\"strutConnector\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/CompoundParts/strutConnector/model.mu\"}, \"reduced\": {\"file\": \"strut.mu\"}}}}\n");
    fclose(f);
}

/* ---- saves -------------------------------------------------------------------------------------------------------------------- */

static kspcore_confignode* fairing_node(const kspcore_confignode* v) {
    kspcore_confignode *p, *m;
    int i, j;
    for (i = 0; (p = kspcore_confignode_get_node(v, "PART", i)) != NULL; ++i)
        for (j = 0; (m = kspcore_confignode_get_node(p, "MODULE", j)) != NULL; ++j)
            if (strcmp(text_of(m, "name"), "ModuleProceduralFairing") == 0) return m;
    CHECK(0 && "no fairing");
    return NULL;
}

/* The pad's vessel moves with the ground: its orbit is at the apoapsis, or nearly. The orbit through the point `altitude` metres up over the same place, with the
 * same speed over the ground to the side (none) and `up` upwards */
static void put_in_the_air(kspcore_confignode* v, double altitude, double up) {
    const double gm = 1.0003416049313476 * 9.80665 * 600000.0 * 600000.0, spin = 2.0 * PI / 21549.425183089825; /* Kerbin: gravity * R^2, one turn */
    kspcore_confignode* o = child(v, "ORBIT", 0);
    const double old_ecc = number(o, "ECC"), old_mean = number(o, "MNA"), r = 600000.0 + altitude, east = spin * r;
    const double sma = 1.0 / (2.0 / r - (east * east + up * up) / gm), p = r * east * r * east / gm, ecc = sqrt(1.0 - p / sma);
    const double nu = acos((p / r - 1.0) / ecc); /* climbing: before the apoapsis */
    const double e = 2.0 * atan(sqrt((1.0 - ecc) / (1.0 + ecc)) * tan(nu / 2.0));
    double e0 = old_mean, nu0;
    int i;
    for (i = 0; i < 200; ++i) e0 = e0 - (e0 - old_ecc * sin(e0) - old_mean) / (1.0 - old_ecc * cos(e0));
    nu0 = 2.0 * atan2(sqrt(1.0 + old_ecc) * sin(e0 / 2.0), sqrt(1.0 - old_ecc) * cos(e0 / 2.0));
    set_number(o, "SMA", sma);
    set_number(o, "ECC", ecc);
    set_number(o, "MNA", e - ecc * sin(e));
    set_number(o, "LPE", number(o, "LPE") + (nu0 - nu) * 180.0 / PI);
    set_value(v, "sit", "FLYING");
    set_value(v, "landed", "False");
    set_value(v, "landedAt", "");
    set_value(v, "displaylandedAt", "");
}

enum { PAD, ORBIT, AIR };
static const char* const kPlace[3] = {"pad", "orbit", "air"};

/* `file` with the craft at `place`, its fairing with this force and this way to open */
static void write_case(int32_t id, int place, double force, int clamshell, const char* file) {
    kspcore_confignode *root = load_save("quicksave"), *v = vessel_node(root, id, NULL), *m = fairing_node(v);
    if (place == ORBIT) put_into_orbit(v, 1, 800000.0, 0.0);
    if (place == AIR) put_in_the_air(v, 5000.0, 300.0);
    set_number(m, "ejectionForce", force);
    set_value(m, "useClamshell", clamshell ? "True" : "False");
    CHECK(number(m, "nArcs") == N_ARCS);
    store_save(root, file);
    kspcore_confignode_release(root);
}

/* ---- the panels ----------------------------------------------------------------------------------------------------------------- */

#define MAX_PANELS 32
static struct panel {
    uint32_t id;
    int cap, section, gone; /* gone: the frame */
    double mass, own_mass;  /* what it weighs (a clamshell half: all of it), the panel alone */
    double speed, ahead;    /* what the ejection gives it; how much faster its pivot can be, see read_panels */
    double start[3];        /* on the part */
    double way;             /* outward since the deploy, last frame */
} panels[MAX_PANELS];
static int n_panels;
static uint32_t fairing_part;
static double widest; /* the largest radius of the fairing */

static const kspcore_part_state* part_state(uint32_t id) {
    const kspcore_snapshot_view* s = snap();
    uint32_t i;
    for (i = 0; i < s->part_count; ++i)
        if (s->parts[i].id == id) return &s->parts[i];
    CHECK(0 && "the part is gone");
    return NULL;
}

/* how far the panel is out from where it sat, along its own way out (across the fairing's axis); 0: it is no more */
static int outward(const struct panel* p, double* way) {
    const kspcore_fairing_panel* list;
    const size_t n = kspcore_fairing_panels(sim, &list);
    const kspcore_part_state* b = part_state(fairing_part);
    size_t i;
    for (i = 0; i < n; ++i)
        if (list[i].id == p->id) {
            const double x = -b->rotation[0], y = -b->rotation[1], z = -b->rotation[2], w = b->rotation[3], r = hypot(p->start[0], p->start[2]);
            const double v[3] = {list[i].position[0] - b->position[0], list[i].position[1] - b->position[1], list[i].position[2] - b->position[2]};
            const double t[3] = {2.0 * (y * v[2] - z * v[1]), 2.0 * (z * v[0] - x * v[2]), 2.0 * (x * v[1] - y * v[0])};
            const double at[2] = {v[0] + w * t[0] + y * t[2] - z * t[1], v[2] + w * t[2] + x * t[1] - y * t[0]};
            CHECK((list[i].flags & KSPCORE_FAIRING_FLYING) != 0);
            *way = ((at[0] - p->start[0]) * p->start[0] + (at[1] - p->start[2]) * p->start[2]) / r;
            return 1;
        }
    return 0;
}

/* the panels as they sit on the part, with what they weigh by the cross sections in the save */
static void read_panels(const char* file, double force, int clamshell) {
    kspcore_confignode *root = load_save(file), *m = fairing_node(vessel_node(root, active()->id, NULL)), *x;
    const kspcore_fairing_panel* list;
    double h[16], r[16], mass[16], half = 0.0;
    int n = 0, i;
    for (i = 0; (x = kspcore_confignode_get_node(m, "XSECTION", i)) != NULL && n < 15; ++i, ++n) h[n] = number(x, "h"), r[n] = number(x, "r");
    kspcore_confignode_release(root);
    CHECK(n >= 3 && r[n - 1] < r[n - 2]);
    h[n] = h[n - 1] + r[n - 1] * ((h[n - 1] - h[n - 2]) / (r[n - 2] - r[n - 1])) * NOSE_TIP; /* FairingPanel.cs:204: the cap's tip */
    r[n] = 0.0;
    for (i = 0, widest = 0.0; i < n; ++i) widest = fmax(widest, r[i]);
    for (i = 0; i < n; ++i) {
        mass[i] = PI * (r[i] + r[i + 1]) * hypot(r[i] - r[i + 1], h[i + 1] - h[i]) / N_ARCS * UNIT_AREA_MASS;
        half += mass[i];
    }
    n_panels = (int)kspcore_fairing_panels(sim, &list);
    CHECK(n_panels == n * N_ARCS && n_panels <= MAX_PANELS);
    for (i = 0; i < n_panels; ++i) {
        struct panel* p = &panels[i];
        memset(p, 0, sizeof *p);
        p->id = list[i].id;
        p->cap = (list[i].flags & KSPCORE_FAIRING_CAP) != 0;
        memcpy(p->start, list[i].position, sizeof p->start);
        /* the section it closes: the one its middle is in (the pivot of the cross sections is PIVOT up) */
        for (p->section = 0; p->section < n - 1 && p->start[1] - PIVOT > h[p->section + 1]; ++p->section) {}
        CHECK((list[i].flags & KSPCORE_FAIRING_FLYING) == 0 && p->start[1] - PIVOT > h[p->section] && p->cap == (p->section == n - 1));
        p->own_mass = mass[p->section];
        p->mass = clamshell ? half : p->own_mass;
        p->speed = clamshell ? force * DT : force * DT / p->mass;
        /* What the shell lists is the pivot, half way up the section, where KSP pushes. The centre of mass of a panel that narrows is lower (or higher): the panel
         * tumbles and the pivot runs ahead of it, by at most MaxAngularVelocity times the distance. That is largest for the centre of a cone whose thickness goes
         * with its radius (the hulls of the arcs are between that and an even wall). A clamshell half is pushed at its centre of mass (:1836). */
        if (!clamshell) {
            const double a = r[p->section], b = r[p->section + 1], low = (a * a + 2.0 * a * b + 3.0 * b * b) / (4.0 * (a * a + a * b + b * b));
            p->ahead = MAX_ANGULAR_VELOCITY * fabs(0.5 - low) * (h[p->section + 1] - h[p->section]);
        }
    }
}

/* ---- a flight --------------------------------------------------------------------------------------------------------------------- */

static int lost_parts(void) {
    int i, n = 0;
    for (i = 0; i < n_seen; ++i)
        if (seen[i].kind == KSPCORE_EVENT_PART_DIED || seen[i].kind == KSPCORE_EVENT_PART_EXPLODED) ++n;
    return n;
}

/* the same section's half on the other side */
static const struct panel* opposite(const struct panel* p) {
    int i;
    for (i = 0; i < n_panels; ++i)
        if (panels[i].section == p->section && panels[i].id != p->id) return &panels[i];
    CHECK(0 && "one half only");
    return NULL;
}

static double undisturbed[3]; /* the root part's place at the end of the flight without a deploy */

static void run(const char* craft, int32_t id, int place, double force, int clamshell, int deploy, int boxes) {
    const int settle = place == AIR ? 15 : 60, end = place == AIR ? 100 : 250;
    char what[200], file[64];
    kspcore_confignode* root;
    double density = 0.0;
    int k, i, index = 0, last = MAX_PANELS;
    uint32_t parts;
    snprintf(file, sizeof file, "case");
    write_case(id, place, force, clamshell, file);
    root = load_save(file);
    CHECK(vessel_node(root, id, &index) != NULL);
    kspcore_confignode_release(root);
    fly(file, index);
    frames(settle);
    n_seen = 0;
    parts = active()->part_count;
    fairing_part = part_with_button(active()->id, "DeployFairing", 0);
    CHECK(fairing_part != 0);
    printf("%s, %s, %.0f kN%s%s: %u parts, %.1f m, %.2f m/s\n", craft, kPlace[place], force, clamshell ? ", clamshell" : "", deploy ? "" : ", NOT deployed", parts,
           active()->altitude, (double)active()->surface_speed);
    if (place == PAD) between("the craft's speed on the pad", active()->surface_speed, 0.0, 0.01);
    if (place == AIR) between("the craft's speed in the air", active()->surface_speed, 200.0, 300.0);
    if (!deploy) {
        frames(1 + end);
        memcpy(undisturbed, active()->root_position, sizeof undisturbed);
        return;
    }
    read_panels(file, force, clamshell);
    density = kspcore_fx(sim)->ship_density;
    command(KSPCORE_CMD_PART_EVENT, (int)fairing_part, 0, 0.0, 0.0, "DeployFairing");
    for (k = 1; k <= end; ++k) {
        frames(1);
        for (i = 0; i < n_panels; ++i) {
            struct panel* p = &panels[i];
            /* the drag of the second step: explicit, of the speed the first one gave */
            const double turned = p->speed * (1.0 - 0.0005 * 4.0 * density * 8.0 * p->speed * DT / p->mass), t = k * DT;
            double way;
            if (p->gone) continue;
            if (!outward(p, &way)) {
                double next = p->way + p->speed * DT;
                if (place == PAD && k == 2) next = p->way + turned * DT;
                p->gone = k;
                snprintf(what, sizeof what, "the way of panel %u when it was taken away in step %d", p->id, k);
                /* on the pad and in the air a light panel's speed grows with every step: the last way seen says nothing */
                if (place == ORBIT || (place == PAD && k == 2)) expect(fabs(next) > 990.0, what, next, 990.0, 1e9);
                continue;
            }
            if (k == 1) {
                printf("    panel %2u%s %.5f t: %8.2f m/s outward, expected %8.2f", p->id, p->cap ? " (cap)" : "      ", p->mass, way / DT, p->speed);
                if (p->ahead > 0.0) printf(" and up to %.2f", p->ahead);
                printf(place == PAD ? ", then %.1f\n" : "\n", turned);
            } else if (place == ORBIT) {
                /* loose panels of one side tumble into each other when their collisions come on: the side as a whole keeps its speed (below) */
                const double off = boxes ? 0.5 : clamshell ? 0.001 : 0.15, by = clamshell ? 0.02 : 0.8;
                snprintf(what, sizeof what, "the way of panel %u after %.2f s", p->id, t);
                if (!between(what, way, (1.0 - off) * p->speed * t - by, boxes ? 1e9 : (1.0 + off) * p->speed * t + by)) p->gone = k;
            } else if (place == PAD && k == 2) {
                snprintf(what, sizeof what, "the speed of panel %u in the second step", p->id);
                between(what, (way - p->way) / DT, turned - 0.02 * fabs(turned) - 2.0 * p->ahead - 0.05, turned + 0.02 * fabs(turned) + 2.0 * p->ahead + 0.05);
            }
            /* a half whose drag does not grow is never further in than it sat */
            if (place == PAD && fabs(turned) < p->speed) {
                snprintf(what, sizeof what, "the way of panel %u after %.2f s", p->id, t);
                if (!expect(way > 0.0, what, way, 0.0, 1e9)) p->gone = k;
            }
            p->way = way;
        }
        for (i = 0; i < n_panels; ++i) {
            /* ComSat Lx is saved leaning by 4.4 degrees: gravity, and in the air the drag of the first step, take both halves to one side. Their mean is the
             * ejection's. 0.4 %: the arcs of a half are not alike, so the push is not quite at the height of the centre of mass where the section is even. */
            const struct panel *p = &panels[i], *o = opposite(p);
            if (k != 1 || p->id > o->id) continue;
            CHECK(!p->gone && !o->gone);
            snprintf(what, sizeof what, "the mean speed of the panels %u and %u in the first step", p->id, o->id);
            between(what, (p->way + o->way) / 2.0 / DT, 0.999 * p->speed - 0.002, (clamshell ? 1.001 : 1.004) * p->speed + p->ahead + 0.002);
        }
        if (place == ORBIT) {
            double done = 0.0, expected = 0.0, all = 0.0;
            for (i = 0; i < n_panels; ++i)
                if (!panels[i].gone && panels[i].section < last) {
                    done += panels[i].own_mass * panels[i].way;
                    expected += panels[i].own_mass * panels[i].speed * k * DT;
                    all += panels[i].own_mass;
                }
            snprintf(what, sizeof what, "the way of all panels together after %.2f s", k * DT);
            if (all > 0.0 && !between(what, done / all, (boxes ? 0.9 : 0.99) * expected / all - 0.3, 1.01 * expected / all + 0.3)) last = 0;
        }
    }
    for (i = 0; i < n_panels; ++i) {
        const double clear = place == ORBIT ? 0.85 * panels[i].speed * end * DT : widest; /* on the pad they fall down beside the craft */
        snprintf(what, sizeof what, "the way of panel %u at the end", panels[i].id);
        if (!panels[i].gone && !expect(place == AIR || panels[i].way > clear, what, panels[i].way, clear, 1e9)) continue;
    }
    between("the number of parts", active()->part_count, parts, parts);
    between("the number of parts lost", lost_parts(), 0, 0);
    if (place != AIR) {
        snprintf(what, sizeof what, "the craft's place, metres from where it is without the deploy,");
        between(what, dist3(active()->root_position, undisturbed), 0.0, boxes ? 0.05 : 0.01);
    }
}

int main(int argc, char** argv) {
    static const char* const kCraft[2] = {"ComSat Lx", "Z-MAP Satellite Launch Kit"};
    /* boxes: the repository's mirror has no models of the parts, they collide as boxes, and the round shell of a slow clamshell touches the corners of the boxes
     * round the Z-MAP's payload on its way out (with the game's models it touches nothing: core/STATUS.md, WP-FIX-26) */
    static const struct {
        int craft, place;
        double force;
        int clamshell, deploy, boxes;
    } kCases[] = {
        {0, PAD, 100.0, 0, 0, 0},   {0, PAD, 100.0, 0, 1, 0},   {0, PAD, 150.0, 1, 1, 0},   {0, ORBIT, 100.0, 0, 0, 0}, {0, ORBIT, 100.0, 0, 1, 0},
        {0, ORBIT, 250.0, 1, 1, 0}, {0, AIR, 100.0, 0, 1, 0},   {0, AIR, 250.0, 1, 1, 0},   {1, PAD, 360.0, 1, 0, 0},   {1, PAD, 360.0, 1, 1, 0},
        {1, ORBIT, 360.0, 1, 0, 0}, {1, ORBIT, 360.0, 1, 1, 1}, {1, ORBIT, 1800.0, 1, 1, 0}, {1, ORBIT, 50.0, 0, 1, 0},
    };
    char path[1024];
    int32_t id = 0;
    size_t i;
    int at = -1;
    if (argc < 6) return 2;
    write_models(argv[3]);
    start_game(argc, argv, "fairing_deploy");
    for (i = 0; i < sizeof kCases / sizeof *kCases; ++i) {
        if (kCases[i].craft != at) {
            at = kCases[i].craft;
            snprintf(path, sizeof path, "%s/Ships/VAB/%s.craft", argv[5], kCraft[at]);
            CHECK(kspcore_game_launch_craft(sim, path, "LaunchPad") == 1);
            enter_flight();
            frames(60);
            CHECK(kspcore_game_quicksave(sim) == 1);
            id = active()->id;
        }
        run(kCraft[at], id, kCases[i].place, kCases[i].force, kCases[i].clamshell, kCases[i].deploy, kCases[i].boxes);
    }
    kspcore_sim_destroy(sim);
    kspcore_game_shutdown();
    printf("%d wrong\n", failures);
    return failures != 0;
}
