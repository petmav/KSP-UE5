// WP-UE-10d: the heat glow and highlight of a part in the host's snapshot (kspcore_part_state).
#pragma once

#include "kspcore/kspcore_frame.h"

namespace ksp {
class Part;
}

namespace ksp::host {

// gaugesOn: the part is of the active vessel and the flight camera is on, so the temperature gauges exist
void ShadePart(Part& part, bool gaugesOn, kspcore_part_state& out);

}  // namespace ksp::host
