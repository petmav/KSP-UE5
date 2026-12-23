/*
 * WP-58a: KSP's debug console and Alt+F12 cheats as text commands.
 *
 * One line in, a status and the text the game would have written to its console out. The commands of ConsoleCommands.cs keep their names,
 * arguments and messages; what the Alt+F12 screens do with buttons and switches is a command of the same kind (help lists them all).
 * A leading "/" or "\" is optional.
 *
 *   const char* text;
 *   int status = kspcore_console_execute(sim, "/cheat infinitepropellant on", &text);
 */
#ifndef KSPCORE_DEBUG_H
#define KSPCORE_DEBUG_H

#include <stddef.h>
#include <stdint.h>

#include "kspcore/kspcore_c.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KSPCORE_CONSOLE_OK 0
#define KSPCORE_CONSOLE_UNKNOWN 1     /* no such command */
#define KSPCORE_CONSOLE_BAD_ARGS 2    /* arguments missing or not understood */
#define KSPCORE_CONSOLE_UNAVAILABLE 3 /* not in this scene or this game mode (no flight, no funding, ...) */
#define KSPCORE_CONSOLE_REFUSED 4     /* a safety check of the Alt+F12 screen refused (add "force" where the screen has the override) */
#define KSPCORE_CONSOLE_FAILED (-1)   /* an error; kspcore_last_error too */

/* runs one line. `text` (may be NULL) receives the answer, lines separated by '\n'; valid until the next call on this sim. */
int kspcore_console_execute(kspcore_sim* sim, const char* line, const char** text);

typedef struct kspcore_console_command {
    const char* name; /* without the "/" */
    const char* help;
} kspcore_console_command;

/* the registered commands, in registration order. Returns how many there are; writes at most `capacity`. */
size_t kspcore_console_commands(kspcore_sim* sim, kspcore_console_command* out, size_t capacity);

/* CheatOptions, as bits */
#define KSPCORE_CHEAT_UNBREAKABLE_JOINTS (1u << 0)
#define KSPCORE_CHEAT_NO_CRASH_DAMAGE (1u << 1)
#define KSPCORE_CHEAT_IGNORE_MAX_TEMPERATURE (1u << 2)
#define KSPCORE_CHEAT_INFINITE_PROPELLANT (1u << 3)
#define KSPCORE_CHEAT_INFINITE_ELECTRICITY (1u << 4)
#define KSPCORE_CHEAT_PAUSE_ON_VESSEL_UNPACK (1u << 5)
#define KSPCORE_CHEAT_BIOMES_VISIBLE (1u << 6)         /* the shell draws the overlay */
#define KSPCORE_CHEAT_ALLOW_PART_CLIPPING (1u << 7)
#define KSPCORE_CHEAT_NON_STRICT_ATTACHMENT (1u << 8)
#define KSPCORE_CHEAT_IGNORE_AGENCY_MINDSET (1u << 9)
#define KSPCORE_CHEAT_IGNORE_EVA_CONSTRUCTION_MASS (1u << 10)
#define KSPCORE_CHEAT_IGNORE_KERBAL_INVENTORY_LIMITS (1u << 11)
#define KSPCORE_CHEAT_MIDDLE_CLICK_SET_POSITION (1u << 12) /* the shell raycasts and sends setposition */

/* the switches that are on now */
uint32_t kspcore_cheats(kspcore_sim* sim);

/* ---- for a debug window: the same things as rows (WP-58b) ------------------------------------------------------------------------- */

/* one switch or figure. group: "cheat" (the CheatOptions), "gravity" (hack gravity: "hack", "factor"), "physics" (PhysicsGlobals) */
typedef struct kspcore_debug_value {
    const char* group;
    const char* name;
    int32_t is_switch; /* value is 0 or 1 */
    int32_t reserved;
    double value;
    double original;   /* what "off" / "/physics reset" goes back to */
} kspcore_debug_value;

/* Returns how many there are; writes at most `capacity`. */
size_t kspcore_debug_values(kspcore_sim* sim, kspcore_debug_value* out, size_t capacity);
/* sets one of them; KSPCORE_CONSOLE_* */
int kspcore_debug_set_value(kspcore_sim* sim, const char* group, const char* name, double value);

typedef struct kspcore_debug_contract {
    const char* type;  /* the contract class */
    const char* title;
    int32_t index;     /* as "/contract accept <index>" takes it (finished: "/contract remove <index>") */
    int32_t finished;
    int32_t state;     /* Contract.State: Generated 0, Offered 1, OfferExpired 2, Declined 3, Cancelled 4, Active 5, Completed 6, DeadlineExpired 7, Failed 8, Withdrawn 9 */
    int32_t prestige;  /* Trivial 0, Significant 1, Exceptional 2 */
    int32_t can_decline;
    int32_t can_cancel;
} kspcore_debug_contract;

typedef struct kspcore_debug_kerbal {
    const char* name;
    const char* trait; /* Pilot, Engineer, Scientist, Tourist */
    int32_t type;      /* Crew 0, Applicant 1, Unowned 2, Tourist 3 */
    int32_t status;    /* Available 0, Assigned 1, Dead 2, Missing 3 */
    int32_t gender;    /* Male 0, Female 1 */
    int32_t level;
    int32_t badass;
    int32_t veteran;
    double experience;
    double courage;
    double stupidity;
} kspcore_debug_kerbal;

/* Return how many there are and write at most `capacity`; the strings are valid until the next call of the same function. */
size_t kspcore_debug_contracts(kspcore_sim* sim, kspcore_debug_contract* out, size_t capacity);
size_t kspcore_debug_kerbals(kspcore_sim* sim, kspcore_debug_kerbal* out, size_t capacity);

#ifdef __cplusplus
}
#endif

#endif
