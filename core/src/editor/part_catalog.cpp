// WP-41a: see include/ksp/editor/part_catalog.hpp.
#include "ksp/editor/part_catalog.hpp"

#include <algorithm>
#include <utility>

#include "ksp/dotnet/text.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/modules/module_engines.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/parts/part_loader.hpp"
#include "ksp/resources/part_resource_library.hpp"
#include "ksp/science/science.hpp"
#include "ksp/serenity/ground_modules.hpp"
#include "ksp/util/ksp_util.hpp"

namespace ksp {

namespace {

using KSP::Localization::Localizer;

std::string Loc(const std::string& s) { return Localizer::Instance() != nullptr ? Localizer::Format(s) : s; }

std::string LowerInvariant(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

int CompareTo(float a, float b) { return a < b ? -1 : a > b ? 1 : 0; }

bool EndsWith(const std::string& s, const std::string& suffix) { return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0; }

std::string Category(const AvailablePart& p) { return kEnum_PartCategories.ToString(p.category); }

// p.moduleInfos.Exists(q => q.moduleName == "Engine"): ModuleEngines.GetModuleTitle (ModuleEngines.cs:2041) is the only module with that title
bool HasEngineInfo(const AvailablePart& p) {
    return p.partPrefab != nullptr && p.partPrefab->FindModuleImplementing([](PartModule& m) { return dynamic_cast<ModuleEngines*>(&m) != nullptr; }) != nullptr;
}

std::vector<std::string> Profiles(const AvailablePart& p) {
    std::vector<std::string> out;
    if (!p.bulkheadProfiles || p.bulkheadProfiles->empty()) return out;
    for (const std::string& s : dotnet::Split(*p.bulkheadProfiles, ",", false)) out.push_back(dotnet::Trim(s));
    return out;
}

std::string RemoveGender(const std::string& s) {   // LingoonaGrammarExtensions.cs:34 LocalizeRemoveGender
    const size_t pos = s.rfind('^');
    return pos == std::string::npos ? s : s.substr(0, pos);
}

}  // namespace

EditorPartCatalog::EditorPartCatalog(const PartLoader& loader, std::vector<std::pair<std::string, std::string>> agencies, bool robotics, bool cargo)
    : loader_(&loader), agencies_(std::move(agencies)), robotics_(robotics), cargo_(cargo) {}

// BasePartCategorizer.cs:246
std::vector<std::string> EditorPartCatalog::SearchTagSplit(std::string_view terms) { return dotnet::Split(LowerInvariant(dotnet::Trim(terms)), " |;,-", true); }

// BasePartCategorizer.cs:207 (TagMatchType, :166: the tag's first character says how it matches)
bool EditorPartCatalog::TermMatchesTag(const std::string& term, std::string tag) {
    const char c = tag.empty() ? '_' : tag[0];
    static const std::string kinds = "<>?)(][}{";
    if (kinds.find(c) != std::string::npos) tag.erase(0, 1);
    const auto contains = [](const std::string& a, const std::string& b) { return a.find(b) != std::string::npos; };
    switch (c) {
        case '?': return term == tag;
        case '[': return dotnet::StartsWith(term, tag);
        case ']': return EndsWith(term, tag);
        case '{': return dotnet::StartsWith(tag, term);
        case '}': return EndsWith(tag, term);
        case '(': return dotnet::StartsWith(term, tag) || dotnet::StartsWith(tag, term);
        case ')': return EndsWith(term, tag) || EndsWith(tag, term);
        case '<': return contains(term, tag);
        case '>': return contains(tag, term);
        default: return contains(term, tag) || contains(tag, term);
    }
}

// BasePartCategorizer.cs:251: every term matches some tag that is at least as long as the term's first three characters
bool EditorPartCatalog::PartMatchesSearch(const AvailablePart& part, const std::vector<std::string>& terms) {
    if (Category(part) == "none") return false;
    const std::vector<std::string> tags = SearchTagSplit(part.tags);
    for (size_t i = terms.size(); i-- > 0;) {
        const size_t least = std::min<size_t>(terms[i].size(), 3);
        bool found = false;
        for (size_t j = tags.size(); j-- > 0 && !found;) found = tags[j].size() >= least && TermMatchesTag(terms[i], tags[j]);
        if (!found) return false;
    }
    return true;
}

// rootPartsOnlyFilter, EditorLogic.cs:476
bool EditorPartCatalog::RootPartsOnly(const AvailablePart& p) {
    if (p.partPrefab == nullptr) return true;
    if (!p.partPrefab->fields.attachRules) throw NullReferenceException("Part.attachRules is null");
    return p.partPrefab->fields.attachRules->allowStack && p.partPrefab->fields.attachRules->allowRoot &&
           p.partPrefab->fields.physicalSignificance == 0 /* FULL */ &&
           p.partPrefab->FindModuleImplementing([](PartModule& m) { return dynamic_cast<ModuleGroundPart*>(&m) != nullptr; }) == nullptr;
}

float EditorPartCatalog::Cost(const AvailablePart& p) { return p.cost + (p.partPrefab != nullptr ? p.partPrefab->GetModuleCosts(p.cost) : 0.0f); }

bool EditorPartCatalog::Excluded(const AvailablePart& p) const {
    if (p.partPrefab == nullptr || p.TechRequired == "Unresearcheable") return true;       // EditorLogic.cs:484 inaccessibleParts
    if (!ResearchAndDevelopment::PartTechAvailable(&p)) return true;                       // ResearchAndDevelopment.cs:264 unresearchedPartTech
    if (lessonFilter && !lessonFilter(p)) return true;                                     // a training lesson's filter
    return p.amountAvailable <= 0;                                                         // EditorPartList.cs:50 AmountAvailableFilter
}

std::vector<const AvailablePart*> EditorPartCatalog::List(const std::function<bool(const AvailablePart&)>& categoryFilter, Sort sort, bool ascending) const {
    std::vector<const AvailablePart*> out;
    for (const std::unique_ptr<AvailablePart>& p : loader_->loadedParts)
        if (!Excluded(*p) && (!categoryFilter || categoryFilter(*p))) out.push_back(p.get());
    // EditorPartList.cs:140 SortingCallback; RUIutils.SortAscDescPrimarySecondary: descending turns the first key only
    const auto key = [sort](const AvailablePart& a, const AvailablePart& b, bool primary) {
        const int title = dotnet::CompareCulture(a.title, b.title);
        switch (sort) {
            case Sort::Mass: return primary ? CompareTo(a.partPrefab->fields.mass, b.partPrefab->fields.mass) : title;
            case Sort::Cost: return primary ? CompareTo(Cost(a), Cost(b)) : title;
            case Sort::Size: return primary ? CompareTo(a.partSize, b.partSize) : title;
            case Sort::Name:
            default: return primary ? title : CompareTo(Cost(a), Cost(b));
        }
    };
    std::stable_sort(out.begin(), out.end(), [&](const AvailablePart* a, const AvailablePart* b) {
        const int first = key(*a, *b, true);
        if (first != 0) return ascending ? first < 0 : first > 0;
        return key(*a, *b, false) < 0;
    });
    return out;
}

std::vector<EditorPartCategory> EditorPartCatalog::Categories(Group group) const {
    std::vector<EditorPartCategory> out;
    switch (group) {
        case Group::Function: {   // PartCategorizer.cs:904-942, filters BasePartCategorizer.cs:58-88
            struct Row {
                const char *name, *tag, *icon, *category;
            };
            static const Row rows[] = {
                {"Pods", "#autoLOC_453549", "stockIcon_pods", "Pods"},
                {"Fuel Tanks", "#autoLOC_453552", "stockIcon_fueltank", "FuelTank"},
                {"Engines", "#autoLOC_453555", "stockIcon_engine", "Engine"},
                {"Command and Control", "#autoLOC_453558", "stockIcon_cmdctrl", "Control"},
                {"Structural", "#autoLOC_453561", "stockIcon_structural", "Structural"},
                {"Robotics", "#autoLOC_8003290", "serenityIcon_robotics", "Robotics"},
                {"Coupling", "#autoLOC_453564", "stockIcon_coupling", "Coupling"},
                {"Payload", "#autoLOC_453567", "stockIcon_payload", "Payload"},
                {"Aerodynamics", "#autoLOC_453570", "stockIcon_aerodynamics", "Aero"},
                {"Ground", "#autoLOC_453573", "stockIcon_ground", "Ground"},
                {"Thermal", "#autoLOC_453576", "stockIcon_thermal", "Thermal"},
                {"Electrical", "#autoLOC_453579", "stockIcon_electrical", "Electrical"},
                {"Communication", "#autoLOC_453582", "stockIcon_communication", "Communication"},
                {"Science", "#autoLOC_453585", "stockIcon_science", "Science"},
                {"Cargo", "#autoLOC_8320001", "stockIcon_cargo", "Cargo"},
                {"Utility", "#autoLOC_453588", "stockIcon_utility", "Utility"},
            };
            for (const Row& r : rows) {
                const std::string cat = r.category;
                if ((cat == "Robotics" && !robotics_) || (cat == "Cargo" && !cargo_)) continue;
                EditorPartCategory c{r.name, Loc(r.tag), r.icon, nullptr};
                if (cat == "Engine") c.filter = [](const AvailablePart& p) { return Category(p) == "Engine" || (Category(p) == "Propulsion" && HasEngineInfo(p)); };
                else if (cat == "FuelTank") c.filter = [](const AvailablePart& p) { return Category(p) == "FuelTank" || (Category(p) == "Propulsion" && !HasEngineInfo(p)); };
                else c.filter = [cat](const AvailablePart& p) { return Category(p) == cat; };
                out.push_back(std::move(c));
            }
            return out;
        }
        case Group::Profile: {   // PartCategorizer.cs:965 CreateCrossSectionFilters
            std::vector<std::string> list;
            for (size_t i = loader_->loadedParts.size(); i-- > 0;)
                for (const std::string& s : Profiles(*loader_->loadedParts[i]))
                    if (std::find(list.begin(), list.end(), s) == list.end()) list.push_back(s);
            std::sort(list.begin(), list.end(), [](const std::string& a, const std::string& b) { return dotnet::CompareCulture(a, b) < 0; });
            struct Row {
                const char *tag, *name, *title, *icon;
            };
            static const Row rows[] = {{"mk2", "Mk 2", "#autoLOC_6004005", "cs_mk2"},
                                       {"mk3", "Mk 3", "#autoLOC_6004006", "cs_mk3"},
                                       {"size4", "Size 4 [5m]", "#autoLOC_8008001", "cs_size4"},
                                       {"size1p5", "Size 1.5 [1.875m]", "#autoLOC_8008000", "cs_size1p5"},
                                       {"size1", "Size 1 [1.25m]", "#autoLOC_6004002", "cs_size1"},
                                       {"size0", "Size 0 [0.625m]", "#autoLOC_6004001", "cs_size0"},
                                       {"srf", "Surface Attach Only", "#autoLOC_6004007", "cs_surface"},
                                       {"size3", "Size 3 [3.75m]", "#autoLOC_6004004", "cs_size3"},
                                       {"size2", "Size 2 [2.5m]", "#autoLOC_6004003", "cs_size2"}};
            for (const std::string& tag : list) {
                EditorPartCategory c{KSPUtil::PrintModuleName(tag), "", "stockIcon_fallback", nullptr};
                for (const Row& r : rows)
                    if (tag == r.tag) c = EditorPartCategory{r.name, Loc(r.title), r.icon, nullptr};
                if (c.title.empty()) c.title = c.name;
                c.filter = [tag](const AvailablePart& p) {   // PartListCategories/BulkheadProfile.cs:10 ExclusionCriteria ("srf" reads the first entry only)
                    if (p.partPrefab == nullptr || !p.bulkheadProfiles || (p.partPrefab->srfAttachNode == nullptr && p.partPrefab->attachNodes.empty())) return false;
                    const std::vector<std::string> ps = dotnet::Split(*p.bulkheadProfiles, ", ", true);
                    if (tag == "srf") return !ps.empty() && ps[0] == "srf";
                    return std::find(ps.begin(), ps.end(), tag) != ps.end();
                };
                out.push_back(std::move(c));
            }
            return out;
        }
        case Group::Resource: {   // PartCategorizer.cs:1294 CreateResourceFilters
            std::vector<std::pair<std::string, std::string>> list;   // resource name, title
            for (const std::unique_ptr<AvailablePart>& p : loader_->loadedParts) {
                if (p->partPrefab == nullptr) continue;
                for (const PartResource& r : p->partPrefab->Resources) {
                    const std::string name = r.resourceName;
                    if (std::any_of(list.begin(), list.end(), [&](const auto& e) { return e.first == name; })) continue;
                    list.emplace_back(name, RemoveGender(Loc(r.info != nullptr ? r.info->displayName() : name)));
                }
            }
            std::stable_sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return dotnet::CompareCulture(a.second, b.second) < 0; });
            static const std::pair<const char*, const char*> icons[] = {{"IntakeAir", "R&D_node_icon_experimentalaerodynamics"}, {"Oxidizer", "fuels_oxidizer"},
                                                                        {"ElectricCharge", "R&D_node_icon_advelectrics"},        {"SolidFuel", "fuels_solidfuel"},
                                                                        {"XenonGas", "fuels_xenongas"},                          {"LiquidFuel", "R&D_node_icon_fuelsystems"},
                                                                        {"Ore", "fuels_ore"},                                    {"MonoPropellant", "fuels_monopropellant"}};
            for (const auto& e : list) {
                EditorPartCategory c{e.second, e.second, "stockIcon_resource", nullptr};
                for (const auto& i : icons)
                    if (e.first == i.first) c.icon = i.second;
                const std::string name = e.first;
                c.filter = [name](const AvailablePart& p) {
                    if (p.partPrefab == nullptr) return false;
                    for (const PartResource& r : p.partPrefab->Resources)
                        if (r.resourceName == name) return true;
                    return false;
                };
                out.push_back(std::move(c));
            }
            return out;
        }
        case Group::Manufacturer: {   // PartCategorizer.cs:1381 CreateManufacturerFilters
            for (const auto& a : agencies_) {
                const std::string title = a.second;
                const auto made = [title](const AvailablePart& p) { return p.manufacturer == title; };
                if (std::none_of(loader_->loadedParts.begin(), loader_->loadedParts.end(), [&](const auto& p) { return made(*p); })) continue;
                out.push_back(EditorPartCategory{a.first, title, "", made});
            }
            const std::string both = Loc("#autoLOC_501640");
            out.push_back(EditorPartCategory{"C7 Aerospace Division and Rockomax Conglomerate", both, "stockIcon_manufacturer", [both](const AvailablePart& p) { return p.manufacturer == both; }});
            return out;
        }
    }
    return out;
}

}  // namespace ksp
