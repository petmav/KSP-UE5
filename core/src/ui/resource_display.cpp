// WP-UE-04: the flight resource panel. Spec: KSP/UI/Screens/ResourceDisplay.cs, KSP/UI/Screens/ResourceItem.cs.
#include "ksp/ui/resource_display.hpp"

#include <algorithm>

#include "ksp/career/format.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/unity/mathf.hpp"

namespace ksp::KSP::UI::Screens {

using ksp::KSP::Localization::Localizer;

namespace {
// LingoonaGrammarExtensions.cs:35 LocalizeRemoveGender
std::string LocalizeRemoveGender(std::string input) {
    input = Localizer::Format(input);
    const size_t num = input.rfind('^');
    if (num != std::string::npos) input.resize(num);
    return input;
}
}  // namespace

// ResourceItem.cs:64 Setup
void ResourceItem::Setup(int id, const std::string& displayName) {
    nameText = LocalizeRemoveGender(displayName);
    resourceID = id;
    firstTime = true;
}

// ResourceItem.cs:78 FixedUpdate (from :112 on; the sums are vessel.parts' or the stage set's)
void ResourceItem::FixedUpdate(double current, double total, float fixedDeltaTime) {
    vesselResourceTotal = total;
    vesselResourceCurrent = current;
    resourceValue = vesselResourceCurrent / vesselResourceTotal;
    if (!firstTime) {
        delta = f32store(fx(static_cast<float>(previousAmount - vesselResourceCurrent)) * (1.0 / fx(fixedDeltaTime)));
        deltaSmoothed = Mathf::Lerp(deltaSmoothed, delta, f32store(fx(fixedDeltaTime) * 50.0));
    } else {
        delta = 0.0f;
        deltaSmoothed = 0.0f;
        firstTime = false;
    }
    previousAmount = vesselResourceCurrent;
}

// ResourceItem.cs:137 Update
void ResourceItem::Update() {
    barValue = static_cast<float>(resourceValue);
    amountText = "<color=#000000>" + career::LocalizeNumber(vesselResourceCurrent, vesselResourceCurrent > 100.0 ? "F0" : "F2") + "</color>";
    maxText = "<color=#000000>" + career::LocalizeNumber(vesselResourceTotal, vesselResourceTotal > 100.0 ? "F0" : "F2") + "</color>";
    if (deltaSmoothed == 0.0f) {
        deltaText = "<color=#000000>(0)</color>";
    } else if (deltaSmoothed < 0.0f) {
        deltaText = "<color=#110000>(-" + career::LocalizeNumber(deltaSmoothed, "F2") + ")</color>";
    } else {
        deltaText = "<color=#000011>(" + career::LocalizeNumber(deltaSmoothed, "F2") + ")</color>";
    }
}

// ResourceDisplay.cs:291 CreateResourceList: resourceHolder is a HashSet (insertion order), filled from the parts and their resources
// back to front
void ResourceDisplay::CreateResourceList(const std::vector<std::vector<ResourceSample>>& parts) {
    resourceItems.clear();
    size_t count = parts.size();
    while (count-- > 0) {
        size_t count2 = parts[count].size();
        while (count2-- > 0) {
            const ResourceSample& r = parts[count][count2];
            if (!r.isVisible) continue;
            if (std::any_of(resourceItems.begin(), resourceItems.end(), [&](const ResourceItem& i) { return i.resourceID == r.id; })) continue;
            resourceItems.emplace_back();
            resourceItems.back().Setup(r.id, r.displayName);
        }
    }
}

}  // namespace ksp::KSP::UI::Screens
