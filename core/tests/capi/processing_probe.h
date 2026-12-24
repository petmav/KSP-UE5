/* WP-28c: what capi.processing reads next to the C ABI (test only): exact values of a loaded part of the active vessel. */
#ifndef PROCESSING_PROBE_H
#define PROCESSING_PROBE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* the snapshot id of the `index`th part `part_name` (AvailablePart.name) of the active vessel, in the order of vessel.parts; 0: none */
uint32_t probe_part(const char* part_name, int index);
/* One value of that part as text ("%.17g" for numbers); "-" when the part is gone. `what`:
 *   temperature | skinTemperature | thermalMass | maxTemp | skinMaxTemp | explode   (Part fields)
 *   res <name> | max <name>                                                       (its PartResource)
 *   vessel latitude | vessel longitude | vessel altitude                            (the active vessel, whatever the part)
 *   total <name>                                                                    (Part.GetConnectedResourceTotals)
 *   <module class>[<index>].<KSPField>, or .core / .factor / .updated for ModuleCoreHeat.CoreTemperature, BaseConverter.lastTimeFactor,
 *   lastUpdateTime of either; .output for the normalizedOutput of a ModuleEngines */
const char* probe_value(uint32_t part_id, const char* what);
/* Time.timeSinceLevelLoad, Planetarium.GetUniversalTime(), TimeWarp.fixedDeltaTime, 1 while the active vessel is packed */
void probe_clock(double* since_load, double* ut, double* fixed_delta_time, int* packed);

#ifdef __cplusplus
}
#endif

#endif
