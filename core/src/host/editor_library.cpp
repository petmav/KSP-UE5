// WP-41a: the part list and the craft browser's list for the shell (include/kspcore/kspcore_editor.h). They need the loaded database and a game, not an
// editor scene. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include <algorithm>
#include <deque>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <vector>

#include "host_internal.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/dotnet/text.hpp"
#include "ksp/editor/part_catalog.hpp"
#include "ksp/host/editor_host.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/resources/part_resource_library.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/game_parameters.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/science/science.hpp"
#include "ksp/ship/ship_construction.hpp"
#include "ksp/ship/ship_template.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/util/collections.hpp"

namespace ksp::host {

namespace fs = std::filesystem;
using KSP::Localization::Localizer;

namespace {
bool IsCraft(std::string extension) {  // DirectoryInfo.GetFiles("*.craft"): the pattern ignores the case
    for (char& c : extension)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return extension == ".craft";
}
}  // namespace

struct EditorLibrary::State {
    std::unique_ptr<EditorPartCatalog> catalog;
    std::vector<EditorPartCategory> categories[4];
    bool built[4] = {false, false, false, false};
    std::deque<std::string> categoryText, partText, craftText;
    std::vector<kspcore_editor_category> categoryView;
    std::vector<kspcore_editor_part_info> partView;
    std::vector<kspcore_editor_part_resource_info> resourceView;
    std::vector<kspcore_craft_file> craftView, subView;
    std::deque<std::string> subText;

    EditorPartCatalog& Catalog() {
        if (catalog) return *catalog;
        GameData& data = ProcessGameData();
        std::vector<std::pair<std::string, std::string>> agencies;  // AgentList.Agencies (Contracts/Agents/AgentList.cs): the AGENT nodes
        for (const ConfigNode* n : data.database.GetConfigNodes("AGENT")) {
            const std::string name = n->GetValue("name").value_or("");
            agencies.emplace_back(name, n->HasValue("title") ? n->GetValue("title").value_or("") : name);
        }
        bool cargo = false;  // PartLoader.CargoPartsLoaded (PartLoader.cs:1035)
        for (const auto& p : data.parts.loadedParts)
            cargo = cargo || (p->partPrefab && p->partPrefab->FindModuleOfClass("ModuleCargoPart") != nullptr);
        catalog = std::make_unique<EditorPartCatalog>(data.parts, std::move(agencies), SaveEnvironment::Current().IsExpansionInstalled("Serenity"), cargo);
        return *catalog;
    }
    const std::vector<EditorPartCategory>& Group(int group) {
        if (group < 0 || group > 3) throw std::invalid_argument("unknown part category group");
        if (!built[group]) categories[group] = Catalog().Categories(static_cast<EditorPartCatalog::Group>(group)), built[group] = true;
        return categories[group];
    }
    static const char* Keep(std::deque<std::string>& pool, std::string text) { return pool.emplace_back(std::move(text)).c_str(); }
};

EditorLibrary::EditorLibrary() : s_(std::make_unique<State>()) {}
EditorLibrary::~EditorLibrary() = default;

size_t EditorLibrary::Categories(int group, const kspcore_editor_category** out) {
    State& s = *s_;
    const auto& list = s.Group(group);
    s.categoryText.clear();
    s.categoryView.clear();
    for (size_t i = 0; i < list.size(); ++i) {
        kspcore_editor_category o{};
        o.struct_size = sizeof(o);
        o.group = group;
        o.index = static_cast<int32_t>(i);
        o.name = State::Keep(s.categoryText, list[i].name);
        o.title = State::Keep(s.categoryText, list[i].title);
        o.icon = State::Keep(s.categoryText, list[i].icon);
        o.part_count = static_cast<int32_t>(s.Catalog().List(list[i].filter, EditorPartCatalog::Sort::Name, true).size());
        s.categoryView.push_back(o);
    }
    if (out != nullptr) *out = s.categoryView.data();
    return s.categoryView.size();
}

size_t EditorLibrary::Parts(const kspcore_editor_part_query& q, bool podSelect, const kspcore_editor_part_info** out,
                            const kspcore_editor_part_resource_info** resources) {
    State& s = *s_;
    if (q.sort < 0 || q.sort > 3) throw std::invalid_argument("unknown sort order");
    std::function<bool(const AvailablePart&)> filter;
    const std::vector<std::string> terms = EditorPartCatalog::SearchTagSplit(q.search != nullptr ? q.search : "");
    if (!terms.empty()) {  // PartCategorizer.SearchFilterResult (KSP/UI/Screens/PartCategorizer.cs): the search replaces the category
        filter = [&terms](const AvailablePart& p) { return EditorPartCatalog::PartMatchesSearch(p, terms); };
    } else if (q.group >= 0) {
        const auto& list = s.Group(q.group);
        if (q.category < 0 || static_cast<size_t>(q.category) >= list.size()) throw std::invalid_argument("no such part category");
        filter = list[static_cast<size_t>(q.category)].filter;
    } else {  // no such list in the game: what its search can find (BasePartCategorizer.cs:253)
        static const int32_t none = static_cast<int32_t>(kEnum_PartCategories.Parse("none"));
        filter = [](const AvailablePart& p) { return p.category != none; };
    }
    s.partText.clear();
    s.partView.clear();
    s.resourceView.clear();
    const auto keep = [&s](std::string t) { return State::Keep(s.partText, std::move(t)); };
    for (const AvailablePart* p : s.Catalog().List(filter, static_cast<EditorPartCatalog::Sort>(q.sort), q.descending == 0)) {
        Part& prefab = *p->partPrefab;
        kspcore_editor_part_info o{};
        o.struct_size = sizeof(o);
        o.model_id = GameProcess::ModelId(p->name);
        o.name = keep(p->name);
        o.title = keep(p->title);
        o.manufacturer = keep(p->manufacturer);
        o.description = keep(p->description);
        o.module_info = keep(p->moduleInfo.value_or(""));
        o.tags = keep(p->tags);
        o.tech_required = keep(p->TechRequired);
        o.bulkhead_profiles = keep(p->bulkheadProfiles.value_or(""));
        o.category = p->category;
        // the tooltip: the price is not below minimumCost (PartListTooltip.cs:223), the mass is the prefab's with its modules (:276)
        const float cost = EditorPartCatalog::Cost(*p);
        o.cost = Mathf::Clamp(cost, p->minimumCost, Mathf::Abs(cost));
        o.mass_dry = f32store(fx(prefab.fields.mass) + fx(prefab.GetModuleMass(prefab.fields.mass)));
        o.mass = f32store(fx(o.mass_dry) + fx(prefab.GetResourceMass()));
        o.crew_capacity = prefab.fields.CrewCapacity;
        o.max_temperature = static_cast<float>(prefab.fields.maxTemp);
        o.crash_tolerance = prefab.fields.crashTolerance;
        o.amount_available = p->amountAvailable;
        o.surface_attach = prefab.fields.attachRules && prefab.fields.attachRules->srfAttach ? 1u : 0u;
        o.greyed_reason = "";
        if (podSelect && !EditorPartCatalog::RootPartsOnly(*p)) {              // EditorLogic.cs:476
            o.greyed = 1;
            o.greyed_reason = keep(Localizer::Format("#autoLOC_124050"));
        } else if (!ResearchAndDevelopment::PartModelPurchased(p)) {           // EditorPartList.cs: the "Unpurchased Filter" greyout
            o.greyed = 1;
            o.greyed_reason = keep(Localizer::Format("#autoLOC_6002378"));
        }
        o.first_resource = static_cast<uint32_t>(s.resourceView.size());
        for (const PartResource& r : prefab.Resources) {
            kspcore_editor_part_resource_info ri{};
            ri.struct_size = sizeof(ri);
            ri.name = keep(r.resourceName);
            ri.title = keep(r.info != nullptr ? Localizer::Format(r.info->displayName()) : r.resourceName);
            ri.amount = r.amount;
            ri.max_amount = r.maxAmount;
            s.resourceView.push_back(ri);
        }
        o.resource_count = static_cast<uint32_t>(s.resourceView.size()) - o.first_resource;
        s.partView.push_back(o);
    }
    if (out != nullptr) *out = s.partView.data();
    if (resources != nullptr) *resources = s.resourceView.data();
    return s.partView.size();
}

size_t EditorLibrary::Crafts(const std::string& gameRoot, int facility, const kspcore_craft_file** out) {
    State& s = *s_;
    if (facility != KSPCORE_FACILITY_VAB && facility != KSPCORE_FACILITY_SPH) throw std::invalid_argument("unknown editor facility");
    const Game* game = HighLogic::CurrentGame();
    if (game == nullptr) throw std::runtime_error("no current game");
    const EditorFacility f = static_cast<EditorFacility>(facility);
    s.craftText.clear();
    s.craftView.clear();
    struct Entry {
        std::string path, name;
        std::unique_ptr<ShipTemplate> tmpl;
    };
    const auto collect = [&](const fs::path& dir, bool stock) {  // CraftBrowserDialog.cs:536 / :613, then :675 OrderByAlphaNumeric(craftName)
        std::vector<std::shared_ptr<Entry>> list;
        std::error_code ec;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec) || !IsCraft(it->path().extension().string())) continue;
            auto e = std::make_shared<Entry>();
            e->path = it->path().generic_string();
            e->name = it->path().stem().string();
            e->tmpl = ShipConstruction::LoadTemplate(e->path);
            if (e->tmpl) list.push_back(std::move(e));
        }
        std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a->name < b->name; });  // the order GetFiles gives on NTFS
        list = util::OrderByAlphaNumeric(list, [](const std::shared_ptr<Entry>& e) { return e->name; });
        for (const auto& e : list) {
            const ShipTemplate& t = *e->tmpl;
            kspcore_craft_file o{};
            o.struct_size = sizeof(o);
            o.path = State::Keep(s.craftText, e->path);
            o.name = State::Keep(s.craftText, Localizer::Format(t.shipName));
            o.description = State::Keep(s.craftText, Localizer::Format(t.shipDescription));
            o.part_count = t.partCount;
            o.stage_count = t.stageCount;
            o.facility = t.shipType == 1 ? KSPCORE_FACILITY_SPH : KSPCORE_FACILITY_VAB;
            o.stock = stock ? 1u : 0u;
            std::string why;
            const bool known = ShipConstruction::IsCompatible(t.config.get(), &why);
            o.compatible = known && t.shipPartsUnlocked ? 1u : 0u;
            o.error = State::Keep(s.craftText, known ? (t.shipPartsUnlocked ? std::string() : Localizer::Format("#autoLOC_6003097")) : why);  // CraftEntry.cs:350
            s.craftView.push_back(o);
        }
    };
    collect(fs::path(ShipConstruction::GetShipsPathFor(HighLogic::SaveFolder(), f)), false);
    if (game->Parameters && game->Parameters->Difficulty.AllowStockVessels)  // DirectoryController.IsStockCraftAvailable
        collect(fs::path(gameRoot) / "Ships" / ShipConstruction::GetShipsSubfolderFor(f), true);
    if (out != nullptr) *out = s.craftView.data();
    return s.craftView.size();
}

namespace {
fs::path SubassemblyFolder() {  // ShipConstruction.cs:952: saves/<save>/Subassemblies beside saves/<save>/Ships
    return fs::path(ShipConstruction::GetShipsPathFor(HighLogic::SaveFolder(), EditorFacility::VAB)).parent_path().parent_path() / "Subassemblies";
}
}  // namespace

size_t EditorLibrary::Subassemblies(const kspcore_craft_file** out) {
    State& s = *s_;
    if (HighLogic::CurrentGame() == nullptr) throw std::runtime_error("no current game");
    s.subText.clear();
    s.subView.clear();
    struct Entry {
        std::string path;
        std::unique_ptr<ShipTemplate> tmpl;
    };
    std::vector<std::shared_ptr<Entry>> list;
    std::error_code ec;
    for (fs::directory_iterator it(SubassemblyFolder(), ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec) || !IsCraft(it->path().extension().string())) continue;
        auto e = std::make_shared<Entry>();
        e->path = it->path().generic_string();
        e->tmpl = ShipConstruction::LoadTemplate(e->path);
        if (e->tmpl && e->tmpl->partCount != 0 && e->tmpl->shipPartsUnlocked) list.push_back(std::move(e));
    }
    // EditorPartList.cs:66 the default sorting: name, then total cost
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) {
        const int byName = dotnet::CompareCulture(a->tmpl->shipName, b->tmpl->shipName);
        return byName != 0 ? byName < 0 : a->tmpl->totalCost < b->tmpl->totalCost;
    });
    for (const auto& e : list) {
        const ShipTemplate& t = *e->tmpl;
        kspcore_craft_file o{};
        o.struct_size = sizeof(o);
        o.path = State::Keep(s.subText, e->path);
        o.name = State::Keep(s.subText, t.shipName);
        o.description = State::Keep(s.subText, t.shipDescription);
        o.part_count = t.partCount;
        o.stage_count = t.stageCount;
        o.facility = t.shipType == 1 ? KSPCORE_FACILITY_SPH : KSPCORE_FACILITY_VAB;
        o.compatible = 1u;
        o.error = "";
        s.subView.push_back(o);
    }
    if (out != nullptr) *out = s.subView.data();
    return s.subView.size();
}

void EditorLibrary::SubassemblyDelete(const std::string& path) {
    std::error_code ec;
    const fs::path file(path);
    if (!IsCraft(file.extension().string()) || !fs::equivalent(file.parent_path(), SubassemblyFolder(), ec) || !fs::remove(file, ec))
        throw std::invalid_argument("no such subassembly: " + path);
}

}  // namespace ksp::host
