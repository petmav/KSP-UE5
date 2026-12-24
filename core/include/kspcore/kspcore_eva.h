/*
 * WP-32b: kerbals outside the ship (EVA) through the C ABI. Additions only: KSPCORE_ABI_VERSION stays 2.
 *
 * A kerbal outside is a vessel of its own (KSP: one part, vessel type EVA). It is in the snapshot like every vessel, it becomes the
 * active vessel a few frames after it left the ship (FlightEVA.SwitchToEVAVesselWhenReady) and it is moved with the keys of the input
 * layer (kspcore_game.h; KSP's bindings: W A S D, left shift = run / jetpack up, left ctrl = jetpack down, space = jump / let go,
 * F = grab, B = board, R = jetpack, L = lamp, Q E = turn). These functions are for flight only and are called between frames.
 *
 * The kerbal's colliders, pivots and animation clips are values of the game's Unity prefabs. The host reads them from
 * <extraction_root>/eva/kerbals.json (core/tools/wp32b/extract_eva_kerbals.py writes it from the user's game copy); without the file
 * kspcore_eva_start fails and says so.
 */
#ifndef KSPCORE_EVA_H
#define KSPCORE_EVA_H

#include <stddef.h>
#include <stdint.h>

#include "kspcore/kspcore_c.h"

#ifdef __cplusplus
extern "C" {
#endif

/* hatch of kspcore_eva_start: the part's own airlock, and another free one of the part when that is obstructed (the portrait's EVA button) */
#define KSPCORE_EVA_ANY_HATCH (-1)

typedef struct kspcore_eva_crew_member {
    const char* name;      /* valid until the next kspcore_eva_* call */
    const char* part_name; /* the part it becomes outside (kerbalEVA, kerbalEVAfemale, kerbalEVASlimSuit ...) */
    const char* trait;     /* Pilot, Engineer, Scientist, Tourist */
    int32_t level;         /* experience, 0..5 */
    int32_t seat;          /* the internal seat, -1: none */
} kspcore_eva_crew_member;

/* The crew of a loaded part, in the order of Part.protoModuleCrew (it changes when somebody leaves or boards): crew_index of
 * kspcore_eva_start. Returns their number; at most `capacity` are written. */
size_t kspcore_eva_crew(kspcore_sim* sim, uint32_t part_id, kspcore_eva_crew_member* out, size_t capacity);

/* The crew member `crew_index` (kspcore_eva_crew) leaves the part through a hatch. `hatch` is the
 * number kspcore_eva_pick_hatch gave, or KSPCORE_EVA_ANY_HATCH. Returns the persistentId of the kerbal's vessel, 0 when refused: then
 * kspcore_eva_refusal() is KSP's message (also posted as a KSPCORE_EVENT_SCREEN_MESSAGE where KSP shows one). */
uint32_t kspcore_eva_start(kspcore_sim* sim, uint32_t part_id, int crew_index, int hatch);
const char* kspcore_eva_refusal(kspcore_sim* sim);

/* The hatch under a world ray (the mouse: 300 m, as KSP's CrewHatchController): 1 with the part and the hatch number, 0 when none, -1 on
 * error. `origin` is relative to the reference body's centre, as every position of the snapshot. */
int kspcore_eva_pick_hatch(kspcore_sim* sim, const double origin[3], const double direction[3], uint32_t* part_id, int* hatch);

/* The kerbal boards the part whose airlock it touches (the Board key without a key). 1 = the kerbal is inside, 0 = refused
 * (kspcore_eva_refusal), -1 = error. When it carries experiments the part has no room for, KSP asks: the first call answers 0 with the
 * question as the refusal and the state has KSPCORE_EVA_BOARD_QUESTION; a second call boards anyway (the data is lost). */
int kspcore_eva_board(kspcore_sim* sim, uint32_t vessel_id);

/* The other button of that question ("Cancel", WP-UE-32): the kerbal stays outside with its data and KSPCORE_EVA_BOARD_QUESTION is off
 * again. 1 = a question was open, 0 = none was, -1 = error. */
int kspcore_eva_board_decline(kspcore_sim* sim, uint32_t vessel_id);

#define KSPCORE_EVA_READY 1u             /* the state machine runs */
#define KSPCORE_EVA_ON_LADDER 2u
#define KSPCORE_EVA_LADDER_IN_REACH 4u   /* F grabs */
#define KSPCORE_EVA_AIRLOCK_IN_REACH 8u  /* B boards: airlock_part_id */
#define KSPCORE_EVA_HAS_JETPACK 16u
#define KSPCORE_EVA_JETPACK_DEPLOYED 32u
#define KSPCORE_EVA_JETPACK_THRUSTING 64u
#define KSPCORE_EVA_HELMET 128u
#define KSPCORE_EVA_NECK_RING 256u
#define KSPCORE_EVA_LAMP 512u
#define KSPCORE_EVA_RAGDOLL 1024u
#define KSPCORE_EVA_HAS_PARACHUTE 2048u
#define KSPCORE_EVA_VISOR_DOWN 4096u
#define KSPCORE_EVA_SYNTHETIC_DATA 8192u /* the prefab data file is a test's */
#define KSPCORE_EVA_BOARD_QUESTION 16384u

typedef struct kspcore_eva_state {
    uint32_t struct_size; /* in: sizeof(kspcore_eva_state) */
    uint32_t flags;
    uint32_t vessel_id;       /* persistentId */
    uint32_t part_id;         /* the kerbal's part (flightID): its pose is in the snapshot */
    uint32_t airlock_part_id; /* 0: none in reach */
    uint32_t ladder_part_id;  /* the part of the ladder held; 0: none */
    const char* crew_name;    /* texts: valid until the next kspcore_eva_* call */
    const char* part_name;    /* kerbalEVA, kerbalEVAfemale, kerbalEVASlimSuit ...: the model to draw */
    const char* fsm_state;    /* KerbalFSM's state name ("Idle (Grounded)", "Walk (Arcade)" ...) */
    const char* animation;    /* the clip with the largest weight */
    const char* prompts;      /* KSP's key prompts of this frame ("[B]: Board", "[Space]: Let go"), one per line; "" when none */
    double state_time;        /* seconds in that state */
    double propellant, propellant_max; /* EVA Propellant, units */
    float animation_time;     /* of `animation`: normalized (1 = one clip length; a looping clip counts on) */
    float speed;              /* m/s: KerbalEVA's current speed along its movement direction */
    float height_from_ground; /* m; -1: nothing below */
    float visor_offset;       /* KerbalEVA's visor texture offset (0 raised, 0.5 lowered) */
    float jetpack_linear[3];  /* the jetpack's command in the part's frame, -1..1: which nozzles blow */
    float jetpack_angular[3]; /* the command to turn (KerbalEVA.cmdRot), in the world's axes */
} kspcore_eva_state;

/* 1 with *out filled, 0 when `vessel_id` is no kerbal outside, -1 on error. vessel_id 0: the active vessel. */
int kspcore_eva_get_state(kspcore_sim* sim, uint32_t vessel_id, kspcore_eva_state* out);

typedef struct kspcore_eva_animation {
    const char* name; /* the AnimationClip */
    float weight;     /* 0..1 within its layer */
    float time;       /* seconds */
    float length;
    float speed;
    int32_t layer;
} kspcore_eva_animation;

/* The clips that play now (weight > 0), by layer then name; the result is their number, at most `capacity` are written. */
size_t kspcore_eva_animations(kspcore_sim* sim, uint32_t vessel_id, kspcore_eva_animation* out, size_t capacity);

/* ---- what the kerbal looks like (WP-UE-32) ---- */

/* The objects on its back that are shown (KerbalEVA.UpdatePackModels), by the KerbalEVA fields that hold them. */
#define KSPCORE_EVA_PACK_JETPACK 1u          /* JetpackTransform */
#define KSPCORE_EVA_PACK_BACKPACK 2u         /* BackpackTransform: the container beside the jetpack */
#define KSPCORE_EVA_PACK_BACKPACK_ALONE 4u   /* BackpackStTransform */
#define KSPCORE_EVA_PACK_STORAGE 8u          /* StorageTransform */
#define KSPCORE_EVA_PACK_STORAGE_SLIM 16u    /* StorageSlimTransform */
#define KSPCORE_EVA_PACK_CHUTE_JETPACK 32u   /* ChuteJetpackTransform: the parachute on the jetpack */
#define KSPCORE_EVA_PACK_CHUTE_ALONE 64u     /* ChuteStTransform */
#define KSPCORE_EVA_PACK_CHUTE_CONTAINER 128u /* ChuteContainerTransform */

typedef struct kspcore_eva_look {
    uint32_t struct_size;       /* in: sizeof(kspcore_eva_look) */
    uint32_t packs;             /* KSPCORE_EVA_PACK_* */
    const char* suit_combo;     /* ProtoCrewMember.ComboId: the name of a SuitCombos.StockCombos entry; "": the prefab's own suit */
    const char* suit_texture;   /* ProtoCrewMember.SuitTexturePath, NormalTexturePath: a GameDatabase texture; "": the combination's */
    const char* normal_texture; /* texts: valid until the next kspcore_eva_* call */
    const char* flag_url;       /* Part.flagURL: the flag on the packs */
    int32_t chute_state;        /* ModuleParachute.deploymentStates: 0 stowed, 1 active, 2 semi deployed, 3 deployed, 4 cut; -1: no parachute */
    float chute_semi_speed;     /* semiDeploymentSpeed, deploymentSpeed: how fast its two clips play */
    float chute_full_speed;
    float chute_semi_pitch;     /* semiDeployedChuteForwardPitch, degrees */
} kspcore_eva_look;

/* 1 with *out filled, 0 when `vessel_id` is no kerbal outside, -1 on error. vessel_id 0: the active vessel. */
int kspcore_eva_get_look(kspcore_sim* sim, uint32_t vessel_id, kspcore_eva_look* out);

typedef struct kspcore_eva_jets {
    const char* group; /* Part.fxGroups name: "X+", "X-", "Y+", ..., "Pitch+", "Yaw-", "Roll+" ... */
    int32_t on;        /* FXGroup.SetLatch */
    float power;       /* FXGroup.SetPower */
} kspcore_eva_jets;

/* The twelve groups of jets of its jetpack as KerbalEVA.updateJetpackEffects left them; the result is their number (0 before the first). */
size_t kspcore_eva_jet_groups(kspcore_sim* sim, uint32_t vessel_id, kspcore_eva_jets* out, size_t capacity);

#ifdef __cplusplus
}
#endif

#endif /* KSPCORE_EVA_H */
