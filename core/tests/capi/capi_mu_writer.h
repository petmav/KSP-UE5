/* WP-FIX-17: a .mu file and a craft file written by a test at run time (SYNTHETIC, no game data): the parts of the format that capi_moving_colliders.c and
 * capi_retracted_ladder.c need. The order is PartReader.cs's; the entry numbers are PartToolsLib.EntryType's (ksp/parts/mu_model.hpp). */
#ifndef CAPI_MU_WRITER_H
#define CAPI_MU_WRITER_H

#include "capi_followups_common.h"

#ifdef _WIN32
#include <direct.h>
#define MAKE_DIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MAKE_DIR(p) mkdir(p, 0777)
#endif

static FILE* mu;
static void i32(int v) { CHECK(fwrite(&v, 4, 1, mu) == 1); }
static void f32(double v) {
    const float f = (float)v;
    CHECK(fwrite(&f, 4, 1, mu) == 1);
}
static void flag(int v) {
    const unsigned char b = v != 0;
    CHECK(fwrite(&b, 1, 1, mu) == 1);
}
static void str(const char* s) { /* .NET BinaryWriter: the length below 128 is one byte */
    const unsigned char n = (unsigned char)strlen(s);
    CHECK(strlen(s) < 128 && fwrite(&n, 1, 1, mu) == 1 && (n == 0 || fwrite(s, 1, n, mu) == n));
}
static void vec(double x, double y, double z) { f32(x), f32(y), f32(z); }
static void node(const char* name, double x, double y, double z) { /* PartReader.cs:205: name, local position, rotation, scale */
    str(name);
    vec(x, y, z);
    f32(0.0), f32(0.0), f32(0.0), f32(1.0);
    vec(1.0, 1.0, 1.0);
}
static void child_begin(void) { i32(0); }     /* ChildTransformStart, then a node */
static void child_end(void) { i32(1); } /* ChildTransformEnd */
static void box(double sx, double sy, double sz, double x, double y, double z) { i32(28), flag(0), vec(sx, sy, sz), vec(x, y, z); }
/* an Animation component with one clip: clip, its curves, clip_end */
static void clip(const char* name, int curves) {
    int i;
    i32(2), i32(1), str(name);
    for (i = 0; i < 6; ++i) f32(0.0);
    i32(0), i32(curves);
}
static void curve(const char* path, const char* property, double seconds, double at0, double at1) { /* PartReader.cs:830: a straight line */
    const double slope = (at1 - at0) / seconds;
    str(path), str(property);
    i32(0), i32(8), i32(8), i32(2);
    f32(0.0), f32(at0), f32(slope), f32(slope), i32(0);
    f32(seconds), f32(at1), f32(slope), f32(slope), i32(0);
}
static void clip_end(void) { str(""), flag(0); }

static void craft_part(FILE* f, const char* id, double x, double y, int stage, const char* links, const char* modules) {
    fprintf(f, "PART\n{\n\tpart = %s\n\tpartName = Part\n\tpos = %.9g,%.9g,0\n\tattPos = 0,0,0\n\tattPos0 = %.9g,%.9g,0\n\trot = 0,0,0,1\n\tattRot = 0,0,0,1\n"
               "\tattRot0 = 0,0,0,1\n\tmir = 1,1,1\n\tsymMethod = Radial\n\tistg = %d\n\tdstg = 0\n\tsidx = 0\n\tsqor = %d\n\tsepI = 0\n\tattm = 0\n\tmodCost = 0\n"
               "\tmodMass = 0\n\tmodSize = 0,0,0\n%s%s}\n",
            id, x, y, x, y, stage, stage, links, modules);
}

/* `state` of the module in a save, for the report of a case that went wrong */
static void print_state(const char* module) {
    kspcore_confignode *root, *v, *p, *m;
    const char* text;
    int i, j, k;
    save("state");
    root = load_save("state");
    for (i = 0; (v = kspcore_confignode_get_node(flight_state(root), "VESSEL", i)) != NULL; ++i)
        for (j = 0; (p = kspcore_confignode_get_node(v, "PART", j)) != NULL; ++j)
            for (k = 0; (m = kspcore_confignode_get_node(p, "MODULE", k)) != NULL; ++k)
                if (strcmp(text_of(m, "name"), module) == 0)
                    printf("    vessel %d, %s: %s is \"%s\"\n", i, text_of(p, "name"), module, (text = kspcore_confignode_get_value(m, "state", 0)) != NULL ? text : "");
    kspcore_confignode_release(root);
}

#endif
