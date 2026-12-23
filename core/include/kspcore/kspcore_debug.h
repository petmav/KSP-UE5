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

#ifdef __cplusplus
}
#endif

#endif
