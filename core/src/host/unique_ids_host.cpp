// WP-FIX-11: the host's seams of Guid.NewGuid() (see unique_ids_host.hpp).
#include "ksp/host/unique_ids_host.hpp"

#include <string>

#include "ksp/host/game_host.hpp"
#include "ksp/inventory/inventory.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/unity/random.hpp"

namespace ksp::host {

Guid NewEnvironmentGuid() {
    Guid g;
    for (int i = 0; i < 4; ++i) {
        const uint32_t r = static_cast<uint32_t>(SaveEnvironment::Current().NewGuidHashCode());
        for (int k = 0; k < 4; ++k) g.bytes[static_cast<size_t>(4 * i + k)] = static_cast<uint8_t>(r >> (8 * k));
    }
    g.bytes[7] = static_cast<uint8_t>((g.bytes[7] & 0x0F) | 0x40);  // version 4 (.NET's byte order)
    g.bytes[8] = static_cast<uint8_t>((g.bytes[8] & 0x3F) | 0x80);
    return g;
}

void InstallUniqueIds(uint32_t& state) {
    SaveEnvironment& env = SaveEnvironment::Current();
    const uint32_t seed = GameProcess::Config().guidSeed;
    env.newGuidHashCode = nullptr;  // SaveEnvironment's own source: the operating system's
    if (seed != 0) {
        state = seed;
        env.newGuidHashCode = [&state] {
            state = state * 1664525u + 1013904223u;
            return static_cast<int32_t>(state);
        };
    }
    // ProtoVessel.cs:859
    InventoryEnvironment::newGuidN = [] { return NewEnvironmentGuid().ToString('N'); };
}

void ReseedUnityRandom() {
    if (GameProcess::Config().guidSeed != 0) return;
    const SaveEnvironment& env = SaveEnvironment::Current();
    UnityRandom::Global().InitState(env.TickCount() ^ env.NewGuidHashCode());
}

}  // namespace ksp::host
