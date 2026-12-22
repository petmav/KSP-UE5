/* WP-UE-04: the oracle of capi.view / capi.flight_slice: compares what the kspcore C ABI "view" domain returns with the C++ view-models
 * (ksp::ui::Hud()) the same frame, bit for bit. Implemented in hud_probe.cpp; called from the pure-C tests. */
#ifndef KSPCORE_TEST_HUD_PROBE_H
#define KSPCORE_TEST_HUD_PROBE_H

#include "kspcore/kspcore_c.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Reads every view of `sim` through the ABI and compares it with the C++ models. Returns the number of mismatching values (each of the
 * first few is printed) and adds the number of values compared to *compared. */
int hud_probe_check(const kspcore_sim* sim, unsigned long long* compared);

#ifdef __cplusplus
}
#endif

#endif
