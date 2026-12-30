// WP-43d: the lines of the map view's knowledge base panels (KSP/UI/Screens/KbApp_*.cs) as data. The kinds are those of
// kspcore/kspcore_panels.h.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ksp {
class CelestialBody;
class Vessel;
}

namespace ksp::ui {

struct KbRow {
    int kind = 0;  // KSPCORE_KB_ROW_*
    std::string label, value, extra, icon;
    double number = 0.0, share = 0.0;
};

// what a panel asks of the scene it is in
struct KbSeams {
    // the seat's name as the interior has it (InternalSeat.displayseatName); "" when there is none
    std::function<std::string(Vessel&, uint32_t partId, int seatIdx)> seatName;
};

enum class KbResourceTab : int { Surface = 0, Ocean = 1, Atmosphere = 2 };  // KbApp_PlanetResources' three toggles
struct KbResourceView {
    KbResourceTab tab = KbResourceTab::Surface;
    bool sortByResource = true, sortAscending = true;  // KbApp_PlanetResources.cs:89
};

std::vector<KbRow> VesselInfoRows(Vessel& v);
std::vector<KbRow> VesselCrewRows(Vessel& v, const KbSeams& seams);
std::vector<KbRow> UnownedInfoRows(Vessel& v);
std::vector<KbRow> PlanetInfoRows(CelestialBody& body);
std::vector<KbRow> PlanetParameterRows(CelestialBody& body);
std::vector<KbRow> PlanetResourceRows(CelestialBody& body, const KbResourceView& view);

}  // namespace ksp::ui
