// WP-48a: the lists of kspcore_lamps.h and the colour picker of the part window.
#pragma once

#include <deque>
#include <string>
#include <vector>

#include "kspcore/kspcore_lamps.h"

namespace ksp {
class Part;
}

namespace ksp::host {

class PartModelHost;

struct LampLists {
    std::vector<kspcore_lamp> lamps;
    std::vector<kspcore_material_color> colors;
    std::deque<std::string> text;  // the strings the entries point to
};

struct LampPart {
    Part* part;
    uint32_t id;
};

void ListLamps(const std::vector<LampPart>& parts, PartModelHost& models, LampLists& out);
// UIPartActionColorPicker.cs:128 OnColorChange. False when the part window of `p` does not offer the picker of that module.
bool SetPartColor(Part& p, int moduleIndex, const char* rgb);

}  // namespace ksp::host
