/* WP-FIX-21: what capi.push reads next to the C ABI (test only): the forces that the parts of the active vessel hand to the physics, noted between the
 * modules' FixedUpdate and FlightIntegrator.Integrate, which applies and clears them (FlightIntegrator.cs:722-734). */
#ifndef PUSH_PROBE_H
#define PUSH_PROBE_H

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 1 when the active vessel has its bodies and is not packed: the forces of every tick from here on are noted, `part_name` is the part that pushes */
int push_arm(const char* part_name);
/* the note of the last tick as one line of JSON; 0: there was no tick since the last call */
int push_write(FILE* out, const char* kind, const char* case_name, const char* label);
/* the thrust limiter of that part's engines and RCS modules, in percent */
void push_limit(double percent);

#ifdef __cplusplus
}
#endif

#endif
