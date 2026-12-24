/*
 * WP-FIX-20: the flight autosave is on by default, as in KSP. Its save marks landed debris at the KSC, which then vanishes (FlightState.cs:57), so a flight whose
 * state hash is watched switches it off, whatever its length. The default itself is guarded by capi.save_twin_autosave.
 */
#ifndef CAPI_AUTOSAVE_OFF_H
#define CAPI_AUTOSAVE_OFF_H

#include <string.h>

#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_career.h"

static int autosave_off(kspcore_sim* sim) {
    kspcore_command c;
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    c.kind = KSPCORE_CMD_FLIGHT_AUTOSAVE;
    return kspcore_commands_submit(sim, &c, 1) == 1;
}

#endif
