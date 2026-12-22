// WP-UE-04: the flight resource panel (the app-launcher "Resources" list) as a view-model.
//
//   ResourceDisplay  KSP/UI/Screens/ResourceDisplay.cs  which resources are listed, in which order, vessel totals or stage totals
//   ResourceItem     KSP/UI/Screens/ResourceItem.cs     one row: amounts, bar value, rate and the three texts
//
// The panel is taken as open (ResourceDisplay.panelEnabled). Not ported: the EVA kerbal's propellant row (ResourceDisplay.cs:355,
// ResourceItem.cs:95), the tooltips, the row's selection / hover highlight.
#pragma once

#include <functional>
#include <string>
#include <vector>

namespace ksp::KSP::UI::Screens {

// one PartResource as the panel reads it
struct ResourceSample {
    int id = 0;
    std::string displayName;  // PartResourceDefinition.displayName
    double amount = 0.0, maxAmount = 0.0;
    bool isVisible = true;
};

class ResourceItem {
public:
    int resourceID = 0;
    std::string nameText;
    double vesselResourceTotal = 0.0, vesselResourceCurrent = 0.0, previousAmount = 0.0;
    float delta = 0.0f;
    float deltaSmoothed = 0.0f;
    double resourceValue = 0.0;
    bool firstTime = true;
    float barValue = 0.0f;  // resourceBar.value as assigned (the Slider clamps it to 0..1)
    std::string amountText, maxText, deltaText;

    void Setup(int id, const std::string& displayName);                        // ResourceItem.cs:64
    void FixedUpdate(double current, double total, float fixedDeltaTime);      // :78 (the sums are the caller's)
    void Update();                                                             // :137
};

class ResourceDisplay {
public:
    bool showStage = false;
    std::vector<ResourceItem> resourceItems;

    // :291 CreateResourceList: `parts` = the resources of the listed parts, in the order the parts are added to the holder's loop
    // (vessel.parts for the vessel view, the stage set's parts for the stage view)
    void CreateResourceList(const std::vector<std::vector<ResourceSample>>& parts);
};

}  // namespace ksp::KSP::UI::Screens
