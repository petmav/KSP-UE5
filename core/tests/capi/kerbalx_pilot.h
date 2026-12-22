/*
 * WP-UE-18: the scripted pilot of the Kerbal X flight to orbit, shared by the pure-C ctest capi.kerbalx_orbit and the Unreal automation test
 * KspUe5.Slice.KerbalXToOrbit, so that both fly the same way. Original test code (no counterpart in KSP).
 *
 * The pilot sees only what a player sees (kx_obs: the altimeter, the speed and vertical speed gauges, the navball attitude, the staging stack,
 * the resource panel, the map view's Ap / Pe, the time warp indicator) and acts only through keys (kx_keys), which the caller puts into the
 * input frame or presses on the input device. It sets no value and calls nothing in core.
 */
#ifndef KSPCORE_TEST_KERBALX_PILOT_H
#define KSPCORE_TEST_KERBALX_PILOT_H

#include <math.h>
#include <string.h>

/* UnityEngine.KeyCode numbers of KSP's default bindings */
#define KX_KEY_SPACE 32   /* stage */
#define KX_KEY_COMMA 44   /* time warp down */
#define KX_KEY_PERIOD 46  /* time warp up */
#define KX_KEY_A 97       /* yaw left */
#define KX_KEY_D 100      /* yaw right */
#define KX_KEY_M 109      /* map view */
#define KX_KEY_S 115      /* pitch up */
#define KX_KEY_T 116      /* SAS */
#define KX_KEY_W 119      /* pitch down */
#define KX_KEY_X 120      /* throttle cut */
#define KX_KEY_Z 122      /* full throttle */

#define KX_DT 0.02
#define KX_SETTLE 100 /* frames on the pad before the pilot touches anything */

enum { KX_PAD, KX_ASCENT, KX_COAST, KX_CIRCULARISE, KX_WARP_UP, KX_WARP_HOLD, KX_WARP_DOWN, KX_DONE, KX_FAILED, KX_PHASES };

static const char* const kx_phase_name[KX_PHASES] = {"pad", "ascent", "coast", "circularise", "warp up", "warp orbit", "warp down", "done", "failed"};

typedef struct kx_obs {
    double ut;
    int warp_index;
    int part_count;
    double com[3];        /* metres from the body's centre, core's (Unity) axes */
    double rotation[4];   /* the vessel's attitude (x, y, z, w) */
    double body_radius;
    double altitude, surface_speed, vertical_speed;
    int current_stage;    /* StageManager.CurrentStage */
    double stage_dv;      /* delta-v (actual) the staging stack shows for the stage now burning */
    double stage_burn;    /* its burn time, s */
    double total_dv_vac;  /* the staging stack's vacuum total */
    double throttle;
    int sas;
    double fuel_rate;     /* the resource panel's Liquid Fuel consumption, units per second */
    int apsides;          /* 1: the map view shows the current orbit's Ap / Pe */
    double ap_alt, pe_alt;
} kx_obs;

typedef struct kx_keys {
    int down[8], held[8], up[8];
    int down_count, held_count, up_count;
} kx_keys;

typedef struct kx_pilot {
    int phase, frame, phase_frame;
    int last_stage_press;
    int stage_presses;
    double prev_err_yaw, prev_err_pitch;
    int held_yaw, held_pitch; /* the key held last frame, 0 none */
    double start_alt;
    double warp_from_ut;
    int release[8]; /* keys tapped last frame: released now */
    int release_count;
    int glance_step;  /* the look at the map view in progress, 0 = none */
    int last_glance;
    int known;        /* Ap / Pe have been read once */
    double ap_alt, pe_alt; /* as last read */
    double rate_ref;  /* the highest consumption rate since the last staging */
    int rate_low;     /* frames in a row below it */
} kx_pilot;

static void kx_pilot_init(kx_pilot* p) {
    memset(p, 0, sizeof *p);
}

/* pressed this frame, released in the next */
static void kx_tap(kx_pilot* p, kx_keys* k, int key) {
    k->down[k->down_count++] = key;
    k->held[k->held_count++] = key;
    p->release[p->release_count++] = key;
}

static void kx_hold(kx_keys* k, int* held, int want) {
    if (*held && *held != want) k->up[k->up_count++] = *held;
    if (want) {
        if (*held != want) k->down[k->down_count++] = want;
        k->held[k->held_count++] = want;
    }
    *held = want;
}

static double kx_dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static void kx_rotate(const double q[4], const double v[3], double out[3]) {
    const double x = q[0], y = q[1], z = q[2], w = q[3];
    const double t[3] = {2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0])};
    out[0] = v[0] + w * t[0] + (y * t[2] - z * t[1]);
    out[1] = v[1] + w * t[1] + (z * t[0] - x * t[2]);
    out[2] = v[2] + w * t[2] + (x * t[1] - y * t[0]);
}

/* Steers the nose to `theta` radians from the local vertical towards east, with the pitch and yaw keys. */
static void kx_steer(kx_pilot* p, const kx_obs* o, double theta, kx_keys* k) {
    const double r = sqrt(kx_dot(o->com, o->com));
    const double up[3] = {o->com[0] / r, o->com[1] / r, o->com[2] / r};
    double east[3] = {-up[2], 0.0, up[0]}; /* cross(up, the body's polar axis): the way the longitude grows */
    const double el = sqrt(kx_dot(east, east));
    double target[3], right[3], fwd[3], err_yaw, err_pitch, rate_yaw, rate_pitch, ahead_yaw, ahead_pitch;
    const double ex[3] = {1, 0, 0}, ez[3] = {0, 0, 1};
    const double dead = 0.6 * 3.14159265358979 / 180.0, lead = 1.2;
    int i;
    for (i = 0; i < 3; ++i) east[i] /= el;
    for (i = 0; i < 3; ++i) target[i] = cos(theta) * up[i] + sin(theta) * east[i];
    kx_rotate(o->rotation, ex, right);
    kx_rotate(o->rotation, ez, fwd);
    err_yaw = asin(fmax(-1.0, fmin(1.0, kx_dot(target, right))));
    err_pitch = asin(fmax(-1.0, fmin(1.0, kx_dot(target, fwd))));
    rate_yaw = (err_yaw - p->prev_err_yaw) / KX_DT;
    rate_pitch = (err_pitch - p->prev_err_pitch) / KX_DT;
    p->prev_err_yaw = err_yaw;
    p->prev_err_pitch = err_pitch;
    ahead_yaw = err_yaw + lead * rate_yaw;
    ahead_pitch = err_pitch + lead * rate_pitch;
    /* the body's +Z is the belly: the nose goes towards +Z with W (pitch down), away from it with S */
    kx_hold(k, &p->held_yaw, ahead_yaw > dead ? KX_KEY_D : ahead_yaw < -dead ? KX_KEY_A : 0);
    kx_hold(k, &p->held_pitch, ahead_pitch > dead ? KX_KEY_W : ahead_pitch < -dead ? KX_KEY_S : 0);
}

static void kx_release(kx_pilot* p, kx_keys* k) {
    kx_hold(k, &p->held_yaw, 0);
    kx_hold(k, &p->held_pitch, 0);
}

/* A stage has run dry when the engines that burn use less fuel than before (a flame-out), or none at all. The player sees this as the
 * consumption rate of the resource panel. */
static void kx_stage(kx_pilot* p, const kx_obs* o, kx_keys* k) {
    if (p->glance_step != 0 || p->frame - p->last_stage_press < 75 || o->current_stage <= 0 || o->throttle < 0.99) return;
    if (o->fuel_rate > p->rate_ref) p->rate_ref = o->fuel_rate;
    p->rate_low = (o->fuel_rate < 0.9 * p->rate_ref || o->fuel_rate < 0.01) ? p->rate_low + 1 : 0;
    if (p->rate_low >= 10) {
        kx_tap(p, k, KX_KEY_SPACE);
        p->last_stage_press = p->frame;
        ++p->stage_presses;
        p->rate_ref = 0.0;
        p->rate_low = 0;
    }
}

/* KSP locks attitude and staging keys while the map view is shown (InputLockManager "MapView"), so a player flies in the flight view and
 * only looks at the map now and then for Ap / Pe: M, read, M. Returns 1 while the look is in progress. */
static int kx_glance(kx_pilot* p, const kx_obs* o, kx_keys* k, int every) {
    if (p->glance_step == 0) {
        if (p->frame - p->last_glance < every) return 0;
        kx_release(p, k);
        kx_tap(p, k, KX_KEY_M);
        p->glance_step = 1;
        return 1;
    }
    if (++p->glance_step == 4) {
        if (o->apsides) {
            p->known = 1;
            p->ap_alt = o->ap_alt;
            p->pe_alt = o->pe_alt;
        }
        kx_tap(p, k, KX_KEY_M);
    } else if (p->glance_step >= 6) {
        p->glance_step = 0;
        p->last_glance = p->frame;
    }
    return 1;
}

static void kx_enter(kx_pilot* p, int phase) {
    p->phase = phase;
    p->phase_frame = p->frame;
}

/* One frame: reads `o`, returns the keys of the next input frame. */
static void kx_pilot_step(kx_pilot* p, const kx_obs* o, kx_keys* k) {
    const double deg = 3.14159265358979 / 180.0;
    const int since = p->frame - p->phase_frame;
    memset(k, 0, sizeof *k);
    {
        int i;
        for (i = 0; i < p->release_count; ++i) k->up[k->up_count++] = p->release[i];
        p->release_count = 0;
    }
    switch (p->phase) {
    case KX_PAD:
        if (p->frame == KX_SETTLE) {
            kx_tap(p, k, KX_KEY_Z);
            kx_tap(p, k, KX_KEY_T);
        } else if (p->frame == KX_SETTLE + 10) {
            kx_tap(p, k, KX_KEY_SPACE);
            p->last_stage_press = p->frame;
            p->stage_presses = 1;
            p->start_alt = o->altitude;
            kx_enter(p, KX_ASCENT);
        }
        break;
    case KX_ASCENT: {
        double theta = 0.0;
        if (o->altitude > 800.0) theta = 90.0 * sqrt(fmin(1.0, (o->altitude - 800.0) / 44000.0));
        if (theta > 85.0) theta = 85.0;
        if (kx_glance(p, o, k, o->altitude > 25000.0 ? 25 : 150)) break;
        if (p->known && p->ap_alt >= 80000.0) {
            kx_release(p, k);
            kx_tap(p, k, KX_KEY_X);
            kx_enter(p, KX_COAST);
            break;
        }
        kx_steer(p, o, theta * deg, k);
        kx_stage(p, o, k);
        break;
    }
    case KX_COAST: {
        /* circularise when the climb that is left takes about half the burn */
        const double r = sqrt(kx_dot(o->com, o->com));
        const double g = 9.81 * (o->body_radius / r) * (o->body_radius / r);
        const double vh = sqrt(fmax(0.0, o->surface_speed * o->surface_speed - o->vertical_speed * o->vertical_speed)) + 174.9;
        const double g_eff = g - vh * vh / r;
        kx_steer(p, o, 90.0 * deg, k);
        if (o->altitude > 70000.0 && o->vertical_speed < g_eff * 30.0) {
            kx_tap(p, k, KX_KEY_Z);
            kx_enter(p, KX_CIRCULARISE);
        } else if (o->vertical_speed < 0.0 && o->altitude < 70000.0) {
            kx_enter(p, KX_FAILED);
        }
        break;
    }
    case KX_CIRCULARISE: {
        /* hold the vertical speed near zero with the nose just above or below the horizon */
        double above = -0.25 * o->vertical_speed;
        const double r = sqrt(kx_dot(o->com, o->com));
        const double vh = sqrt(fmax(0.0, o->surface_speed * o->surface_speed - o->vertical_speed * o->vertical_speed)) + 174.9;
        const double g_eff = 9.81 * (o->body_radius / r) * (o->body_radius / r) - vh * vh / r;
        above += 2.5 * fmax(0.0, g_eff);
        if (above > 40.0) above = 40.0;
        if (above < -15.0) above = -15.0;
        if (kx_glance(p, o, k, 25)) break;
        if (p->known && p->pe_alt > 72000.0) {
            kx_release(p, k);
            kx_tap(p, k, KX_KEY_X);
            kx_enter(p, KX_WARP_UP);
            break;
        }
        kx_steer(p, o, (90.0 - above) * deg, k);
        kx_stage(p, o, k);
        break;
    }
    case KX_WARP_UP: /* the map view (the orbit is on screen), then three presses of '.', one a second: rails warp 50x */
        if (since == 10) kx_tap(p, k, KX_KEY_M);
        if (since > 0 && since % 100 == 0) kx_tap(p, k, KX_KEY_PERIOD);
        if (since >= 300) {
            p->warp_from_ut = o->ut;
            kx_enter(p, KX_WARP_HOLD);
        }
        break;
    case KX_WARP_HOLD: /* one orbit */
        if (o->ut - p->warp_from_ut > 2000.0) kx_enter(p, KX_WARP_DOWN);
        break;
    case KX_WARP_DOWN:
        if (since % 20 == 0 && o->warp_index > 0) kx_tap(p, k, KX_KEY_COMMA);
        if (since >= 250 && o->warp_index == 0) kx_enter(p, KX_DONE);
        break;
    default:
        break;
    }
    ++p->frame;
}

#endif
