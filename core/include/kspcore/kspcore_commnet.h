/* WP-39c: the communication network of the hosted game (CommNet): its ground stations, its switch and values in the game's difficulty
 * parameters, the active vessel's state for the signal display, and the links for the map. Additions only; KSPCORE_ABI_VERSION stays 2.
 *
 * The network runs in the flight, tracking station and space center scenes while the current game has CommNet enabled. The ground stations
 * are game data: core/tools/wp39c/extract_commnet_homes.py writes them from the game copy and the shell hands the text over once. Without
 * them a new game (and a mission) has CommNet off, and a loaded game that has it on runs no network either (kspcore_commnet_available). */
#ifndef KSPCORE_COMMNET_H
#define KSPCORE_COMMNET_H

#include "kspcore/kspcore_game.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The STATION blocks of the extraction tool. 0 = ok, -1 = see kspcore_last_error.
 *
 * Where the shell loads them from: <data root>/commnet/commnet_stations.cfg, the data root being the directory the other extracted game
 * data is in (in a checkout ue5/GameAssets, gitignored). Write it there with
 *     python core/tools/wp39c/extract_commnet_homes.py --game <game copy> --lib <harness/lib>
 * whose --out defaults to that directory. Read the file once after the sim is created and pass its text here. */
int kspcore_commnet_set_stations(kspcore_sim* sim, const char* config_text);

/* 1: ground station data was given, the CommNet switch of the difficulty settings has its effect. 0: none, so the network never runs
 * ("no ground station data"): the shell should show the switch as unavailable. -1 = no sim. Needs no game. */
int kspcore_commnet_available(kspcore_sim* sim);

/* GameParameters.Difficulty.EnableCommNet and CommNetParams. */
typedef struct kspcore_commnet_settings {
    uint32_t struct_size;
    int32_t enabled;                    /* EnableCommNet */
    int32_t require_signal_for_control; /* requireSignalForControl */
    int32_t plasma_blackout;            /* plasmaBlackout */
    int32_t ground_stations;            /* enableGroundStations: the stations besides the space center */
    float range_modifier;               /* rangeModifier (vessel antennas) */
    float dsn_modifier;                 /* DSNModifier (ground stations) */
    float occlusion_vacuum;             /* occlusionMultiplierVac */
    float occlusion_atmosphere;         /* occlusionMultiplierAtm */
} kspcore_commnet_settings;

/* The current game's values. struct_size is set by the caller. 0 = ok, -1 = no game. */
int kspcore_commnet_get_settings(kspcore_sim* sim, kspcore_commnet_settings* out);
/* Writes them into the current game (they are saved with it); a running network is rebuilt at the next frame. */
int kspcore_commnet_set_settings(kspcore_sim* sim, const kspcore_commnet_settings* in);

typedef struct kspcore_commnet_state {
    uint32_t struct_size;
    int32_t running;        /* the scene's network exists */
    int32_t stations;       /* ground stations with a node in it */
    int32_t has_vessel;     /* the active vessel has a network node; the rest is zero without one */
    int32_t connected;      /* CommNetVessel.IsConnected */
    int32_t connected_home; /* CommNetVessel.IsConnectedHome */
    int32_t signal;         /* SignalStrength: 0 None, 1 Red, 2 Orange, 3 Yellow, 4 Green */
    int32_t control_state;  /* VesselControlState (flags) */
    int32_t control_level;  /* Vessel.ControlLevel: 0 none, 1 partial unmanned, 2 partial manned, 3 full */
    int32_t in_plasma;      /* plasma blackout is acting */
    int32_t hops;           /* links of the control path */
    double strength;        /* CommNetVessel.SignalStrength, 0..1 */
} kspcore_commnet_state;

/* The active vessel. struct_size is set by the caller. 0 = ok, -1 = see kspcore_last_error. */
int kspcore_commnet_get_state(kspcore_sim* sim, kspcore_commnet_state* out);

#define KSPCORE_COMMNET_NAME 128
typedef struct kspcore_commnet_line {
    double from[3], to[3];      /* relative to the dominant body's centre, as the snapshot's vessels and bodies */
    double strength;            /* 0..1 */
    int32_t kind;               /* HopType: 0 relay, 1 control point, 2 home */
    int32_t on_path;            /* part of the active vessel's control path */
    char from_name[KSPCORE_COMMNET_NAME], to_name[KSPCORE_COMMNET_NAME]; /* UTF-8, station names as the game names them */
} kspcore_commnet_line;

/* path_only 0: every link of the network (the map's lines). 1: the active vessel's control path from the vessel to its end.
 * Writes at most `capacity` entries (out may be null with capacity 0) and returns how many there are, -1 on error. */
int kspcore_commnet_get_lines(kspcore_sim* sim, int path_only, kspcore_commnet_line* out, int capacity);

#ifdef __cplusplus
}
#endif
#endif
