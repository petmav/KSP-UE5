// WP-41a: the part list and the craft browser's list for the shell (include/kspcore/kspcore_editor.h). They need the loaded database and a game, not an
// editor scene. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/.
#include <algorithm>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <stdexcept>
#include <vector>

#include "host_internal.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/dotnet/text.hpp"
#include "ksp/core/log.hpp"
#include "ksp/editor/part_catalog.hpp"
#include "ksp/fineprint/prebuilt.hpp"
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
#include "ksp/util/ksp_util.hpp"
#include "ksp/util/collections.hpp"

namespace ksp::host {

namespace fs = std::filesystem;
using KSP::Localization::Localizer;
using ksp::Contracts::Lite::CraftProfileInfo;

namespace {
bool IsCraft(std::string extension) {  // DirectoryInfo.GetFiles("*.craft"): the pattern ignores the case
    for (char& c : extension)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return extension == ".craft";
}
std::string StripTags(std::string t) {  // TextMeshPro rich text: <color=..>, <b>; the shell draws plain text
    for (size_t a = t.find('<'); a != std::string::npos; a = t.find('<', a)) {
        const size_t b = t.find('>', a);
        if (b == std::string::npos) break;
        if (a + 1 < t.size() && t[a + 1] == '<') {  // a Lingoona <<1>> is not a tag
            a = b + 2;
            continue;
        }
        t.erase(a, b - a + 1);
    }
    while (!t.empty() && (t.front() == ' ' || t.front() == '*')) t.erase(t.begin());
    while (!t.empty() && (t.back() == ' ' || t.back() == '*' || t.back() == '\n')) t.pop_back();
    return t;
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
    struct CraftFile {
        bool read = false, ok = false;
        CraftProfileInfo info;
    };
    std::map<std::string, CraftFile> craftCache;  // by path
    const CraftFile& Read(const std::string& path);
    static kspcore_craft_file Row(std::deque<std::string>& pool, const std::string& path, CraftProfileInfo info, bool stock);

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

std::string UnusablePartsMessage(const ConfigNode& craft) {
    const std::string ship = Localizer::Format(craft.GetValue("ship").value_or(""));
    std::vector<std::string> names;
    std::string text;
    for (const ConfigNode* node : craft.GetNodes("PART")) {
        const std::string* value = node->GetValuePtr("part");
        const std::string name = value != nullptr ? KSPUtil::GetPartName(*value) : std::string();
        if (std::find(names.begin(), names.end(), name) != names.end()) continue;
        names.push_back(name);
        const AvailablePart* p = ProcessGameData().parts.getPartInfoByName(name);
        if (p != nullptr) continue;
        std::string line = Localizer::Format("#autoLOC_8004243", {ship, name});  // CraftProfileInfo.cs:383
        while (!line.empty() && (line.back() == '\n' || line.back() == ' ')) line.pop_back();
        text += (text.empty() ? "" : "; ") + line;
    }
    return text;
}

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

std::string EditorLibrary::CategoryName(int group, int category) {
    const auto& list = s_->Group(group);
    return category >= 0 && static_cast<size_t>(category) < list.size() ? list[static_cast<size_t>(category)].name : std::string();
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

// CraftProfileInfo.GetSaveData (CraftProfileInfo.cs:330): a craft file is read in full only when it has changed since the last reading. KSP keeps that
// reading in a .loadmeta file beside the craft (:345 SaveToMetaFile); the port keeps it in memory and writes nothing into a game or save folder.
const EditorLibrary::State::CraftFile& EditorLibrary::State::Read(const std::string& path) {
    const int64_t written = CraftProfileInfo::GetLastWriteTime(path);
    CraftFile& file = craftCache[path];
    if (file.read && file.info.lastWriteTime == written) return file;
    file = CraftFile{};
    file.read = true;
    try {
        if (const ConfigNode::NodePtr root = ConfigNode::Load(path)) {
            file.info.LoadDetailsFromCraftFile(*root, path, false, false);
            file.info.description = dotnet::Replace(file.info.description, "\xC2\xA8", "\n");  // :183 Replace('\u00a8', '\n')
            file.ok = true;
        }
    } catch (const std::exception& e) {
        log::Error("[CraftProfileInfo]: Failed to read the craft file " + path + ": " + e.what());  // :349
    }
    file.info.lastWriteTime = written;
    return file;
}

kspcore_craft_file EditorLibrary::State::Row(std::deque<std::string>& pool, const std::string& path, CraftProfileInfo info, bool stock) {
    // what may differ from one opening to the next (CraftProfileInfo.cs:189): the parts the player has researched
    info.UnavailableShipParts.clear();
    bool experimental = false;
    for (const std::string& name : info.partNames) {
        const AvailablePart* p = ProcessGameData().parts.getPartInfoByName(name);
        if (p != nullptr && ResearchAndDevelopment::IsExperimentalPart(p)) experimental = true;
        if (p == nullptr || !ResearchAndDevelopment::PartTechAvailable(p)) info.UnavailableShipParts.push_back(name);
    }
    const bool version = info.compatibility == VersionCompareResult::COMPATIBLE;
    const bool unlocked = info.shipPartsUnlocked(), modules = info.shipPartModulesAvailable();
    const auto text = [&pool](std::string t) { return Keep(pool, StripTags(std::move(t))); };
    kspcore_craft_file o{};
    o.struct_size = sizeof(o);
    o.path = Keep(pool, path);
    o.name = Keep(pool, Localizer::Format(info.shipName));
    o.description = Keep(pool, Localizer::Format(info.description));
    o.part_count = info.partCount;
    o.stage_count = info.stageCount;
    o.facility = info.shipFacility == EditorFacility::SPH ? KSPCORE_FACILITY_SPH : KSPCORE_FACILITY_VAB;
    o.stock = stock ? 1u : 0u;
    o.compatible = version && unlocked && modules ? 1u : 0u;
    o.total_cost = info.totalCost;
    o.total_mass = info.totalMass;
    o.size[0] = info.shipSize.x, o.size[1] = info.shipSize.y, o.size[2] = info.shipSize.z;
    o.experimental = experimental ? 1u : 0u;
    o.can_load = 1u;                      // CraftBrowserDialog.cs:968
    o.can_launch = unlocked ? 1u : 0u;    // VesselSpawnDialog.cs:126, :1320
    std::string warning, launch;
    if (!version) {
        warning = launch = Localizer::Format("#autoLOC_8004246");
    } else {
        if (unlocked && modules) warning = experimental ? Localizer::Format("#autoLOC_6003094") : std::string();
        else if (unlocked) warning = Localizer::Format("#autoLOC_8004266");
        else warning = Localizer::Format("#autoLOC_6003097");
        if (!unlocked) launch = Localizer::Format("#autoLOC_482988");
        else if (experimental) launch = Localizer::Format("#autoLOC_482982");
        else if (!modules) launch = Localizer::Format("#autoLOC_8004266");
    }
    o.warning = text(std::move(warning));
    o.launch_warning = text(std::move(launch));
    o.details = text(info.GetErrorMessage());
    o.error = o.compatible != 0 ? Keep(pool, std::string()) : o.warning;
    return o;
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
    };
    const auto collect = [&](const fs::path& dir, bool stock) {  // CraftBrowserDialog.cs:536 / :613, then :675 OrderByAlphaNumeric(craftName)
        std::vector<std::shared_ptr<Entry>> list;
        std::error_code ec;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec) || !IsCraft(it->path().extension().string())) continue;
            list.push_back(std::make_shared<Entry>(Entry{it->path().generic_string(), it->path().stem().string()}));
        }
        std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a->name < b->name; });  // the order GetFiles gives on NTFS
        list = util::OrderByAlphaNumeric(list, [](const std::shared_ptr<Entry>& e) { return e->name; });
        for (const auto& e : list) {
            const State::CraftFile& file = s.Read(e->path);
            if (file.ok) s.craftView.push_back(State::Row(s.craftText, e->path, file.info, stock));
        }
    };
    collect(fs::path(ShipConstruction::GetShipsPathFor(HighLogic::SaveFolder(), f)), false);
    if (game->Parameters && game->Parameters->Difficulty.AllowStockVessels)  // DirectoryController.IsStockCraftAvailable
        collect(fs::path(gameRoot) / "Ships" / ShipConstruction::GetShipsSubfolderFor(f), true);
    if (out != nullptr) *out = s.craftView.data();
    return s.craftView.size();
}

namespace {
fs::path SubassemblyFolder() {  // ShipConstruction.cs:952: saves/<save>/Subassemblies
    return fs::path(ShipConstruction::GetShipsPathFor(HighLogic::SaveFolder()) + "Subassemblies");
}
}  // namespace

size_t EditorLibrary::Subassemblies(const kspcore_craft_file** out) {
    State& s = *s_;
    if (HighLogic::CurrentGame() == nullptr) throw std::runtime_error("no current game");
    s.subText.clear();
    s.subView.clear();
    struct Entry {
        std::string path;
        const State::CraftFile* file;
    };
    std::vector<Entry> list;
    std::error_code ec;
    for (fs::directory_iterator it(SubassemblyFolder(), ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec) || !IsCraft(it->path().extension().string())) continue;
        const std::string path = it->path().generic_string();
        const State::CraftFile& file = s.Read(path);
        if (file.ok && file.info.partCount != 0) list.push_back({path, &file});
    }
    // EditorPartList.cs currentSubassemblySorting (line 66), the default sorting: name, then total cost
    std::sort(list.begin(), list.end(), [](const Entry& a, const Entry& b) {
        const int byName = dotnet::CompareCulture(a.file->info.shipName, b.file->info.shipName);
        return byName != 0 ? byName < 0 : a.file->info.totalCost < b.file->info.totalCost;
    });
    for (const Entry& e : list) {
        kspcore_craft_file o = State::Row(s.subText, e.path, e.file->info, false);
        // EditorPartList.cs:415: only those whose parts are all known and researched; their names are shown as written
        if (o.can_launch == 0u) continue;
        o.name = State::Keep(s.subText, e.file->info.shipName);
        o.description = State::Keep(s.subText, e.file->info.description);
        o.compatible = 1u;
        o.error = State::Keep(s.subText, std::string());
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
