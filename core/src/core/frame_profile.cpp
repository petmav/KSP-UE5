// WP-PERF-1: see ksp/core/frame_profile.h. Compiled only with -DKSPCORE_FRAME_PROFILE=ON.
#include "ksp/core/frame_profile.h"

#ifdef _MSC_VER
#include <intrin.h>
#else
#include <x86intrin.h>
#endif

namespace {
constexpr int kStages = 40;
uint64_t ticks_[kStages];
const char* names_[kStages];
int count_ = 0;
uint64_t last_ = 0;
}  // namespace

extern "C" void kspcore_frame_profile_lap(int* stage, const char* name) {
    const uint64_t now = __rdtsc();
    if (name != nullptr) {
        if (*stage < 0 && count_ < kStages) names_[*stage = count_++] = name;
        if (*stage >= 0) ticks_[*stage] += now - last_;
    }
    last_ = __rdtsc();
}

extern "C" int kspcore_frame_profile_take(uint64_t* ticks, int capacity) {
    const int n = count_ < capacity ? count_ : capacity;
    for (int i = 0; i < n; ++i) ticks[i] = ticks_[i];
    for (uint64_t& t : ticks_) t = 0;
    return n;
}

extern "C" const char* kspcore_frame_profile_name(int stage) { return stage >= 0 && stage < count_ ? names_[stage] : nullptr; }
