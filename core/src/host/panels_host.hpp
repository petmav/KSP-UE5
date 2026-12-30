// WP-43d: the flight information panels (include/kspcore/kspcore_panels.h): the knowledge base panels of the map view, the action
// groups panel and its editor, temperature gauges, crew portraits, time warp and date read-outs.
#pragma once

#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "action_panel.hpp"
#include "ksp/ui/kb_panels.hpp"
#include "kspcore/kspcore_panels.h"

namespace ksp {
class CelestialBody;
class ProtoCrewMember;
class Vessel;
}
namespace ksp::interior {
class InteriorSystem;
}

namespace ksp::host {

class PanelsHost {
public:
    PanelsHost();
    ~PanelsHost();  // releases the action editor's lock

    struct Seams {
        std::function<bool()> mapShown;
        std::function<void(Vessel*& vessel, CelestialBody*& body)> mapFocus;  // the map camera's target
        std::function<interior::InteriorSystem*()> interiors;                // null when there are none
        std::function<float()> screenWidth;
        std::function<void(const std::string& text, float seconds)> overlayMessage;  // FlightOverlays' persistent line
        std::function<void(const std::string& text)> screenMessage;
    } seams;

    bool Command(const kspcore_command& c);  // false: not one of this header's
    void Update(float unscaledDeltaTime);    // the panels' MonoBehaviour.Update
    bool ActionEditorOpen() const { return editorOpen_; }
    ActionPanelView* ActionEditor() { return editorOpen_ ? &actionView_ : nullptr; }  // kspcore_editor.h in flight

    bool Kb(kspcore_kb_view& out);
    size_t KbPanel(int app, const kspcore_kb_row** out);
    bool ActionGroupsApp(kspcore_action_app& out);
    bool Temperature(kspcore_temperature_view& out);
    bool Portraits(kspcore_portrait_view& out);
    bool TimeReadout(kspcore_time_view& out);

private:
    struct Focus {
        int type = KSPCORE_KB_NONE;
        Vessel* vessel = nullptr;
        CelestialBody* body = nullptr;
    };
    Focus MapFocus() const;
    bool ActionGroupsUnlocked() const;
    void OpenActionEditor();
    void CloseActionEditor();
    void SyncGallery();
    std::vector<std::shared_ptr<ProtoCrewMember>> GalleryCrew();
    const char* Keep(std::deque<std::string>& pool, std::string s) { return pool.emplace_back(std::move(s)).c_str(); }

    ui::KbResourceView resources_;
    std::deque<std::string> kbText_, rowText_, appText_, portraitText_, timeText_;
    std::vector<kspcore_kb_app> kbApps_;
    std::vector<kspcore_kb_row> kbRows_;

    EditorActionGroups flightGroups_;
    ActionPanelView actionView_;
    bool editorOpen_ = false, editorStopped_ = false;
    float editorSince_ = 0.0f, scaleBefore_ = 1.0f;

    std::vector<kspcore_temperature_gauge> gauges_;

    Vessel* galleryVessel_ = nullptr;
    int capacity_ = 3, maxCapacity_ = 3, first_ = 0, count_ = 0;
    std::vector<kspcore_portrait> portraits_;

    bool clockUT_ = false;  // METDisplay.displayUT
};

}  // namespace ksp::host
