// WP-UE-02: VesselAutopilotUI.LateUpdate and PatchRendering's relativity / node predicates against
// core/tools/wpue02/flight_panels_reference.py (tests/data/wpue02_panels.csv).
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/ui/flight_panels.hpp"

using namespace ksp;
using ksp::ui::VesselAutopilotUI;

TEST_CASE("wpue02 flight panels against the python reference") {
    std::ifstream file(std::string(KSPCORE_TEST_DATA_DIR) + "/wpue02_panels.csv");
    REQUIRE(file.good());
    VesselAutopilotUI sas;
    CelestialBody body;
    body.Radius = 600000.0;
    int rows = 0, bad = 0;
    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::vector<double> f;
        std::stringstream s(line.substr(2));
        std::string cell;
        while (std::getline(s, cell, ',')) f.push_back(std::strtod(cell.c_str(), nullptr));
        auto at = [&](size_t i) { return static_cast<int>(f.at(i)); };
        ++rows;
        if (line[0] == 'S') {
            sas.activeModes.clear();
            for (int i = 0; i < VesselAutopilotUI::kButtons; i++)
                if ((at(0) >> i) & 1) sas.activeModes.push_back(i);
            const auto a = sas.Update({at(1) != 0, at(2) != 0, at(3) != 0, at(4) != 0, at(5), static_cast<uint32_t>(at(6))});
            int shown = 0, usable = 0, lit = 0;
            for (int i = 0; i < VesselAutopilotUI::kButtons; i++) {
                shown |= sas.modeButtons[static_cast<size_t>(i)].shown << i;
                usable |= sas.modeButtons[static_cast<size_t>(i)].interactable << i;
                lit |= sas.modeButtons[static_cast<size_t>(i)].state << i;
            }
            bad += sas.uiIsActive != (at(7) != 0) || a.disable != (at(8) != 0) || a.setMode != at(9) || shown != at(10) || usable != at(11) ||
                   lit != at(12);
        } else if (line[0] == 'R') {
            const auto mode = ui::PatchRelativityMode(static_cast<ui::RelativityMode>(at(0)), at(1) != 0, at(2) != 0, at(3) != 0, at(4) != 0);
            bad += static_cast<int>(mode) != at(5);
        } else {
            Orbit o;
            o.referenceBody = &body;
            o.patchStartTransition = static_cast<Orbit::PatchTransitionType>(at(1));
            o.patchEndTransition = static_cast<Orbit::PatchTransitionType>(at(2));
            o.eccentricity = f.at(3);
            o.timeToAp = f.at(4);
            o.timeToPe = f.at(5);
            o.StartUT = f.at(6);
            o.EndUT = f.at(7);
            o.vel = Vector3d(f.at(8), 0.0, 0.0);
            o.semiMajorAxis = f.at(9);
            const ui::PatchNodeFlags n = ui::PatchNodesVisible(at(0) != 0, o);
            bad += (static_cast<int>(n.ap) | n.pe << 1 | n.end << 2 | n.refBody << 3) != at(10);
        }
    }
    CHECK(rows > 3600);
    CHECK(bad == 0);
}
