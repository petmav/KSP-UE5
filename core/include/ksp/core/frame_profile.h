/*
 * WP-PERF-1: where the time of a hosted frame goes. A build switch, off by default (cmake -DKSPCORE_FRAME_PROFILE=ON): without it
 * KSP_FRAME_LAP is an empty statement and nothing of this is compiled into kspcore.
 *
 * KSP_FRAME_LAP(name) gives the time since the previous lap of the frame to stage `name`; laps are not nested and all on the sim thread.
 * tools/perf/frame_bench.c takes the counters once per frame.
 */
#pragma once

#ifdef KSPCORE_FRAME_PROFILE

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void kspcore_frame_profile_lap(int* stage, const char* name); /* *stage: -1 at first, then the stage's number; name NULL: start only */
int kspcore_frame_profile_take(uint64_t* ticks, int capacity); /* copies and clears the counters (rdtsc ticks); returns the stage count */
const char* kspcore_frame_profile_name(int stage);             /* NULL past the last stage */

#ifdef __cplusplus
}
#endif

#define KSP_FRAME_LAP(name)                                    \
    do {                                                       \
        static int kspFrameStage = -1;                         \
        kspcore_frame_profile_lap(&kspFrameStage, name);       \
    } while (0)

#else
#define KSP_FRAME_LAP(name) ((void)0)
#endif
