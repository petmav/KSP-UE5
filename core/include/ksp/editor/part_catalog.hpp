// WP-41a: what the editor's part list shows. PartCategorizer.cs (the filter groups and their subcategories), BasePartCategorizer.cs (the function filters and the
// search), EditorPartList.cs (the refresh order: exclude filters, amount available, category or search, sort) and the two filters EditorLogic adds
// (EditorLogic.cs:476 rootPartsOnly, :484 inaccessibleParts) and ResearchAndDevelopment.Start adds (:264 unresearched, :265 unpurchased).
//
// Not ported: "Filter by Module" (it lists the IModuleInfo titles of the prefabs' modules, which PartLoader's port does not collect), "Filter by Tech Level" (the
// tier table is the PartCategorizer prefab's data), subassemblies, variant themes and custom categories.
// Deviations: List<T>.Sort is unstable, parts that compare equal keep PartLoader's order here; AvailablePart.partSize is 0 for every part (it needs the renderers),
// so the size sort is the title sort.
#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ksp/parts/available_part.hpp"

namespace ksp {

class PartLoader;

// PartCategorizer.Category as the shell needs it (a SUBCATEGORY button)
struct EditorPartCategory {
    std::string name;    // PartCategorizerButton.categoryName
    std::string title;   // categorydisplayName, localised
    std::string icon;    // IconLoader name; "" = an agency logo
    std::function<bool(const AvailablePart&)> filter;   // EditorPartListFilter.FilterCriteria
};

class EditorPartCatalog {
public:
    enum class Group : int { Function = 0, Profile = 1, Resource = 2, Manufacturer = 3 };
    enum class Sort : int { Name = 0, Mass = 1, Cost = 2, Size = 3 };   // EditorPartList.SortingCallback's button

    // `agencies`: AgentList.Instance.Agencies as (Name, Title); robotics = ExpansionsLoader.IsExpansionInstalled("Serenity"); cargo = PartLoader.CargoPartsLoaded
    EditorPartCatalog(const PartLoader& loader, std::vector<std::pair<std::string, std::string>> agencies, bool robotics, bool cargo);

    std::vector<EditorPartCategory> Categories(Group group) const;

    // EditorPartList.RefreshPartList (:319) / RefreshSearchList (:310) with the filters above; `categoryFilter` null = no categorizer filter
    std::vector<const AvailablePart*> List(const std::function<bool(const AvailablePart&)>& categoryFilter, Sort sort, bool ascending) const;
    // the parts the exclude filters let through (:319, first two lines)
    bool Excluded(const AvailablePart& p) const;
    // WP-57b: the exclude filter a training lesson puts on the list (EditorPartList.ExcludeFilters): false = the part is not listed
    static inline std::function<bool(const AvailablePart&)> lessonFilter;

    static std::vector<std::string> SearchTagSplit(std::string_view terms);              // BasePartCategorizer.cs:246
    static bool TermMatchesTag(const std::string& term, std::string tag);                // :194
    static bool PartMatchesSearch(const AvailablePart& part, const std::vector<std::string>& terms);   // :251
    static bool RootPartsOnly(const AvailablePart& p);                                   // EditorLogic.cs:476
    static float Cost(const AvailablePart& p);                                           // cost + partPrefab.GetModuleCosts(cost)

private:
    const PartLoader* loader_;
    std::vector<std::pair<std::string, std::string>> agencies_;
    bool robotics_, cargo_;
};

}  // namespace ksp
