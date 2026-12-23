// WP-46a: see ksp/ui/space_center_screens.hpp.
#include "ksp/ui/space_center_screens.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>

#include "ksp/career/career.hpp"
#include "ksp/career/format.hpp"
#include "ksp/contracts/agents.hpp"
#include "ksp/contracts/contract.hpp"
#include "ksp/contracts/contract_system.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/dotnet/text.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/kerbals/experience.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/proto_vessel.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/science/science.hpp"
#include "ksp/space_center/space_center_building.hpp"
#include "ksp/util/ksp_util.hpp"

namespace ksp::ui::sc {
namespace {

using KSP::Localization::Localizer;
using GE = events::GameEvents;

std::string Loc(const char* tag) { return Localizer::Format(tag); }
std::string Loc(const char* tag, const std::vector<std::string>& args) { return Localizer::Format(tag, args); }

// EnumExtensions.displayDescription / Description: the [Description] tag of the member, localised
template <class E>
std::string Desc(E v) {
    for (const auto& m : ksp::dotnet::EnumTraits<E>::members)
        if (m.value == v) return m.description != nullptr ? Localizer::Format(m.description) : std::string(m.name);
    return {};
}

Game& CurrentGame() {
    Game* g = SaveEnvironment::Current().currentGame;
    if (g == nullptr) throw std::runtime_error("no current game");
    return *g;
}

double Now() { return SaveUniversalTime(); }

bool Contains(const std::vector<const AvailablePart*>& v, const AvailablePart* p) { return std::find(v.begin(), v.end(), p) != v.end(); }

std::vector<const AvailablePart*> LoadedParts() {
    return ScienceEnvironment::loadedParts ? ScienceEnvironment::loadedParts() : std::vector<const AvailablePart*>();
}

const AvailablePart* PartByName(const std::string& name) {
    const auto& f = SaveEnvironment::Current().getPartInfoByName;
    return f ? f(name) : nullptr;
}

std::vector<std::string> Split(const std::string& s, const char* separators, bool removeEmpty) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (std::string_view(separators).find(c) != std::string_view::npos) {
            if (!removeEmpty || !cur.empty()) out.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!removeEmpty || !cur.empty()) out.push_back(cur);
    return out;
}

std::string Trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

// ---- RDTechTreeSearchBar ----------------------------------------------------------------------------------------------------------

// RDTechTreeSearchBar.cs:255 (ToLowerInvariant: ASCII)
std::vector<std::string> SearchTagSplit(const std::string& terms) {
    std::string t = Trim(terms);
    for (char& c : t)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return Split(t, " |;,-", true);
}

bool Has(const std::string& s, const std::string& t) { return s.find(t) != std::string::npos; }
bool Starts(const std::string& s, const std::string& t) { return s.rfind(t, 0) == 0; }
bool Ends(const std::string& s, const std::string& t) { return s.size() >= t.size() && s.compare(s.size() - t.size(), t.size(), t) == 0; }

// RDTechTreeSearchBar.cs:173 TagMatchType / :205 TermMatchesTag (the tag's first character selects the comparison)
bool TermMatchesTag(const std::string& term, std::string tag) {
    const char c = tag.empty() ? '_' : tag[0];
    if (std::string_view("<>?)(][}{").find(c) != std::string_view::npos) tag.erase(0, 1);
    switch (c) {
        case '?': return term == tag;
        case '[': return Starts(term, tag);
        case ']': return Ends(term, tag);
        case '{': return Starts(tag, term);
        case '}': return Ends(tag, term);
        case '(': return Starts(term, tag) || Starts(tag, term);
        case ')': return Ends(term, tag) || Ends(tag, term);
        case '<': return Has(term, tag);
        case '>': return Has(tag, term);
        default: return Has(term, tag) || Has(tag, term);
    }
}

// RDTechTreeSearchBar.cs:262 PartMatchesSearch
bool PartMatchesSearch(const AvailablePart& part, const std::vector<std::string>& terms) {
    if (part.category == -1) return false;  // PartCategories.none
    const std::vector<std::string> tags = SearchTagSplit(part.tags);
    for (int i = static_cast<int>(terms.size()) - 1; i >= 0; --i) {
        const std::string& term = terms[static_cast<size_t>(i)];
        const size_t need = std::min<size_t>(term.size(), 3);
        bool found = false;
        for (int j = static_cast<int>(tags.size()) - 1; j >= 0 && !found; --j)
            found = tags[static_cast<size_t>(j)].size() >= need && TermMatchesTag(term, tags[static_cast<size_t>(j)]);
        if (!found) return false;
    }
    return true;
}

// RDTechTreeSearchBar.cs:113 SearchForNode / :153 SelectPartIcons: a part is highlighted when its name contains the text or its tags match
bool SearchHit(const AvailablePart& p, const std::string& search, const std::vector<std::string>& terms) {
    return !search.empty() && (Has(p.name, search) || PartMatchesSearch(p, terms));
}

// ---- the tree ---------------------------------------------------------------------------------------------------------------------

struct Node {
    RDTech tech;
    std::shared_ptr<ProtoTechNode> state;  // R&D's record (shared: RDTech.partsPurchased aliases it)
    std::string nodeName, icon;
    bool anyParentToUnlock = false;
    float x = 0.0f, y = 0.0f, z = 0.0f, scale = 0.6f;
    std::vector<int> parents;
    std::vector<std::string> lineFrom, lineTo;
};

std::string Value(const ConfigNode& n, const char* name, const char* fallback = "") {
    const auto v = n.GetValue(name);
    return v ? std::string(*v) : std::string(fallback);
}

// bool.Parse
bool Flag(const std::string& s) {
    bool b = false;
    if (!ksp::dotnet::TryParseBool(s, b)) throw std::runtime_error("not a bool: " + s);
    return b;
}

// RDTechTree.cs:223 LoadTechTree (the RDNode side) with RDTech.cs:61 Warmup / :70 Start / :271 Load and RDNode.cs:731 Load
std::vector<Node> LoadTree() {
    std::vector<Node> nodes;
    std::vector<const ConfigNode*> configs;
    for (ConfigNode* n : RDTechTree::GetTreeConfigNode()->GetNodes("RDNode")) configs.push_back(n);
    const std::vector<const AvailablePart*> parts = LoadedParts();
    for (const ConfigNode* c : configs) {
        Node node;
        RDTech& t = node.tech;
        t.techID = Value(*c, "id");
        t.title = Value(*c, "title");
        t.description = Value(*c, "description");
        if (c->HasValue("cost")) {
            t.scienceCost = ksp::dotnet::ParseInt32(*c->GetValue("cost"));
            t.available = t.scienceCost == 0;
        }
        if (c->HasValue("hideEmpty")) t.hideIfNoParts = Flag(*c->GetValue("hideEmpty"));
        for (const AvailablePart* p : parts)
            if (p->TechRequired == t.techID) t.partsAssigned.push_back(p);
        if (ResearchAndDevelopment::Instance != nullptr) {
            node.state = ResearchAndDevelopment::Instance->GetTechState(t.techID);
            if (node.state) {
                t.available = node.state->state == RDTech_State::Available;
                t.partsPurchased = node.state->partsPurchased;
            }
        }
        node.nodeName = Value(*c, "nodeName", "newNode");
        node.anyParentToUnlock = c->HasValue("anyToUnlock") && Flag(*c->GetValue("anyToUnlock"));
        node.icon = Value(*c, "icon", "RDicon_generic");
        if (c->HasValue("pos")) {
            const std::vector<std::string> xyz = Split(*c->GetValue("pos"), ",", false);
            if (xyz.size() == 3) {
                node.x = ksp::dotnet::ParseSingle(xyz[0]);
                node.y = ksp::dotnet::ParseSingle(xyz[1]);
                node.z = ksp::dotnet::ParseSingle(xyz[2]);
            }
        }
        if (c->HasValue("scale")) node.scale = ksp::dotnet::ParseSingle(*c->GetValue("scale"));
        nodes.push_back(std::move(node));
    }
    // RDNode.cs:755 LoadLinks, RDNode.Parent
    for (size_t i = 0; i < nodes.size(); ++i) {
        for (const ConfigNode* p : configs[i]->GetNodes("Parent")) {
            const std::string id = Value(*p, "parentID");
            for (size_t j = 0; j < nodes.size(); ++j)
                if (nodes[j].tech.techID == id) {
                    nodes[i].parents.push_back(static_cast<int>(j));
                    nodes[i].lineFrom.push_back(Value(*p, "lineFrom"));
                    nodes[i].lineTo.push_back(Value(*p, "lineTo"));
                    break;
                }
        }
    }
    return nodes;
}

// RDNode.cs:436 GetVisiblePartsCount
int Visible(const std::vector<const AvailablePart*>& parts) {
    int n = 0;
    for (const AvailablePart* p : parts)
        if (!p->TechHidden) ++n;
    return n;
}

// RDNode.cs:325 UpdateGraphics
RDNodeState NodeState(const std::vector<Node>& nodes, const Node& node, float scienceCap) {
    RDNodeState state;
    const RDTech& t = node.tech;
    if (t.available) {
        state = RDNodeState::Researched;
    } else {
        const CurrencyModifierQuery q =
            CurrencyModifierQuery::RunQuery(TransactionReasons::RnDTechResearch, 0.0f, static_cast<float>(-t.scienceCost), 0.0f);
        const float cost = f32store(0.0 - (fx(q.GetInput(Currency::Science)) + fx(q.GetEffectDelta(Currency::Science))));
        state = cost < scienceCap ? RDNodeState::Researchable : RDNodeState::Faded;
    }
    if (t.hideIfNoParts && Visible(t.partsAssigned) + Visible(t.partsPurchased) == 0) return RDNodeState::Hidden;
    int done = 0, open = 0;
    for (int p : node.parents) (nodes[static_cast<size_t>(p)].tech.available ? done : open)++;
    if (open != 0 && !(done > 0 && node.anyParentToUnlock)) state = RDNodeState::Faded;
    return state;
}

int FindNode(const std::vector<Node>& nodes, const std::string& techID) {
    for (size_t i = 0; i < nodes.size(); ++i)
        if (nodes[i].tech.techID == techID) return static_cast<int>(i);
    return -1;
}

std::string CostLine(TransactionReasons reason, float funds, float science, float reputation, bool inverted = true, bool useColors = false,
                     bool insufficient = true, bool percentage = false, const std::string& separator = ", ") {
    return CurrencyModifierQuery::RunQuery(reason, funds, science, reputation)
        .GetCostLine(inverted, useColors, insufficient, percentage, separator);
}

// RDPartList.cs:126 AddParts / :163 AddPartListItem: purchased parts first, then the assigned ones; TechHidden parts are not listed
std::vector<RDPartView> PartList(const Node& node, const std::string& search, const std::vector<std::string>& terms) {
    std::vector<RDPartView> out;
    auto add = [&](const AvailablePart* p, bool purchased) {
        if (p->TechHidden) return;
        RDPartView v;
        v.name = p->name;
        v.title = p->title;
        v.entryCost = p->entryCost;
        v.purchased = purchased;
        v.searchHit = SearchHit(*p, search, terms);
        if (purchased) {
            v.label = Loc("#autoLOC_470883");
        } else if (Funding::Instance != nullptr) {
            v.label = CostLine(TransactionReasons::RnDPartPurchase, static_cast<float>(-p->entryCost), 0.0f, 0.0f, true, false, true, true);
            if (!node.tech.available) v.label = "<color=#d5e6f2>" + v.label + "</color>";  // XKCDColors.HexFormat.LightBlueGrey
        }
        out.push_back(std::move(v));
    };
    for (const AvailablePart* p : node.tech.partsPurchased) add(p, true);
    for (const AvailablePart* p : node.tech.partsAssigned)
        if (!Contains(node.tech.partsPurchased, p)) add(p, false);
    return out;
}

// RDController.cs:222 UpdatePurchaseButton: what the parts still to buy cost
struct Purchase {
    bool any = false;  // some assigned part is not purchased
    int count = 0, cost = 0;
};
Purchase PurchaseSum(const Node& node) {
    Purchase r;
    std::vector<const AvailablePart*> seen;
    for (const AvailablePart* p : node.tech.partsAssigned) {
        if (!Contains(node.tech.partsPurchased, p)) r.any = true;
    }
    if (!r.any) return r;
    for (const AvailablePart* p : node.tech.partsAssigned) {
        if (Contains(node.tech.partsPurchased, p) || Contains(seen, p)) continue;
        if (!p->TechHidden) {
            ++r.count;
            r.cost += p->entryCost;
        }
        seen.push_back(p);
        for (std::string id : Split(p->identicalParts, ",", false)) {
            std::replace(id.begin(), id.end(), '_', '.');
            if (const AvailablePart* q = PartByName(Trim(id))) seen.push_back(q);
        }
    }
    return r;
}

// RDTech.cs:152 PurchasePart with :163 HandlePurchase
void Purchase1(Node& node, const AvailablePart* ap) {
    if (!Contains(node.tech.partsAssigned, ap) || Contains(node.tech.partsPurchased, ap) || !node.state) return;
    node.tech.partsPurchased.push_back(ap);
    node.state->partsPurchased = node.tech.partsPurchased;
    GE::OnPartPurchased.Fire(const_cast<AvailablePart*>(ap));
    const std::vector<std::string> ids = Split(ap->identicalParts, ",", false);
    for (int i = static_cast<int>(ids.size()) - 1; i >= 0; --i) {
        std::string id = ids[static_cast<size_t>(i)];
        std::replace(id.begin(), id.end(), '_', '.');
        AvailablePart* other = const_cast<AvailablePart*>(PartByName(Trim(id)));
        if (other != nullptr && !Contains(node.tech.partsPurchased, other) && other->TechRequired == ap->TechRequired) {
            other->costsFunds = false;
            node.tech.partsPurchased.push_back(other);
            node.state->partsPurchased = node.tech.partsPurchased;
            GE::OnPartPurchased.Fire(other);
            other->costsFunds = true;
        }
    }
    // ProtoTechNode.UpdateFromTechNode, ResearchAndDevelopment.SetTechState
    node.state->techID = node.tech.techID;
    node.state->state = node.tech.available ? RDTech_State::Available : RDTech_State::Unavailable;
    node.state->scienceCost = node.tech.scienceCost;
    node.state->partsPurchased = node.tech.partsPurchased;
    ResearchAndDevelopment::Instance->SetTechState(node.tech.techID, node.state);
}

}  // namespace

// RDController.cs:97
float RDScienceCostLimit() {
    return GameVariables::Instance->GetScienceCostLimit(ScenarioUpgradeableFacilities::GetFacilityLevel(SpaceCenterFacility::ResearchAndDevelopment));
}

std::vector<RDNodeView> RDNodes(const std::string& search) {
    const std::vector<Node> nodes = LoadTree();
    const float cap = RDScienceCostLimit();
    const std::vector<std::string> terms = SearchTagSplit(search);
    std::vector<RDNodeView> out;
    for (const Node& n : nodes) {
        RDNodeView v;
        v.id = n.tech.techID;
        v.nodeName = n.nodeName;
        v.title = n.tech.title;
        v.description = n.tech.description;
        v.icon = n.icon;
        v.x = n.x;
        v.y = n.y;
        v.z = n.z;
        v.scale = n.scale;
        v.scienceCost = n.tech.scienceCost;
        v.state = NodeState(nodes, n, cap);
        v.anyParentToUnlock = n.anyParentToUnlock;
        v.parents = n.parents;
        v.lineFrom = n.lineFrom;
        v.lineTo = n.lineTo;
        v.partsTotal = Visible(n.tech.partsAssigned);
        // PartsNotUnlocked (RDNode.cs:418-422)
        v.partsNotUnlocked = std::max(0, Visible(n.tech.partsAssigned) - Visible(n.tech.partsPurchased));
        for (const AvailablePart* p : n.tech.partsAssigned) v.searchHit = v.searchHit || SearchHit(*p, search, terms);
        out.push_back(std::move(v));
    }
    return out;
}

// RDController.cs:168 ShowNodePanel / :196 UpdatePanel
RDPanelView RDPanel(const std::string& techID, const std::string& search) {
    RDPanelView v;
    const std::vector<Node> nodes = LoadTree();
    const int i = FindNode(nodes, techID);
    if (i < 0) return v;
    const Node& n = nodes[static_cast<size_t>(i)];
    const RDNodeState state = NodeState(nodes, n, RDScienceCostLimit());
    if (state == RDNodeState::Hidden) return v;
    v.nodeShown = true;
    v.id = techID;
    v.title = n.tech.title;
    v.description = n.tech.description;
    if (n.parents.size() > 1)
        v.requiresCaption = n.anyParentToUnlock ? Loc("#autoLOC_469075") : Loc("#autoLOC_469079");
    else
        v.requiresCaption = n.parents.size() == 1 ? Loc("#autoLOC_469084") : Loc("#autoLOC_469091");
    v.requires_ = n.parents;
    v.parts = PartList(n, search, SearchTagSplit(search));
    if (n.tech.available) {
        const Purchase p = PurchaseSum(n);
        if (p.any && p.count > 0) {
            const CurrencyModifierQuery q =
                CurrencyModifierQuery::RunQuery(TransactionReasons::RnDPartPurchase, static_cast<float>(-p.cost), 0.0f, 0.0f);
            v.button = RDButton::Purchase;
            v.buttonText = Loc("#autoLOC_7003283", {std::to_string(p.count), q.GetCostLine()});
            v.buttonEnabled = q.CanAfford();
        }
    } else if (state != RDNodeState::Faded) {
        v.button = RDButton::Research;
        v.buttonEnabled = true;
        v.buttonText = Loc("#autoLOC_469120", {CostLine(TransactionReasons::RnDTechResearch, 0.0f, static_cast<float>(-n.tech.scienceCost),
                                                        0.0f, true, false, false)});
    }
    return v;
}

// RDController.cs:134 -> RDTech.cs:90 ResearchTech / :121 UnlockTech
ActionResult RDResearch(const std::string& techID) {
    ActionResult r;
    std::vector<Node> nodes = LoadTree();
    const int i = FindNode(nodes, techID);
    if (i < 0) return r;
    Node& n = nodes[static_cast<size_t>(i)];
    // the button exists only on a node that is neither researched nor faded (RDController.cs:196)
    if (!n.tech.available && NodeState(nodes, n, RDScienceCostLimit()) != RDNodeState::Researchable) {
        // a node over the facility's science limit: ResearchTech's own refusal says so (RDTech.cs:105)
        const float limit = RDScienceCostLimit();
        if (static_cast<float>(n.tech.scienceCost) > limit) r.message = Loc("#autoLOC_299404", {career::FormatNumber(limit, "N0")});
        return r;
    }
    ResearchAndDevelopment* host = ResearchAndDevelopment::Instance;
    RDTech& t = n.tech;
    auto fire = [&](RDTech_OperationResult result) { GE::OnTechnologyResearched.Fire({&t, result}); };
    if (t.available) {
        fire(RDTech_OperationResult::Failure);
        return r;
    }
    if (host != nullptr) {
        if (!CurrencyModifierQuery::RunQuery(TransactionReasons::RnDTechResearch, 0.0f, static_cast<float>(-t.scienceCost), 0.0f)
                 .CanAfford([&](Currency c) { r.message = Loc("#autoLOC_299393", {Desc(c)}); })) {
            fire(RDTech_OperationResult::NotEnoughFunds);
            return r;
        }
        const float limit = RDScienceCostLimit();
        if (static_cast<float>(t.scienceCost) > limit) {
            r.message = Loc("#autoLOC_299404", {career::FormatNumber(limit, "N0")});
            fire(RDTech_OperationResult::ScienceCostLimitExceeded);
            return r;
        }
        host->AddScience(static_cast<float>(-t.scienceCost), TransactionReasons::RnDTechResearch);
        if (!n.state) n.state = std::make_shared<ProtoTechNode>();
        t.available = true;
        if (Funding::Instance == nullptr || CurrentGame().Parameters->Difficulty.BypassEntryPurchaseAfterResearch) {
            // RDTech.cs:181 AutoPurchaseAllParts
            for (int k = static_cast<int>(t.partsAssigned.size()) - 1; k >= 0; --k) {
                const AvailablePart* p = t.partsAssigned[static_cast<size_t>(k)];
                if (!Contains(t.partsPurchased, p)) {
                    t.partsPurchased.push_back(p);
                    GE::OnPartPurchased.Fire(const_cast<AvailablePart*>(p));
                }
            }
        }
        n.state->techID = t.techID;
        n.state->state = RDTech_State::Available;
        n.state->scienceCost = t.scienceCost;
        n.state->partsPurchased = t.partsPurchased;
        host->SetTechState(t.techID, n.state);
    } else {
        t.available = true;
    }
    fire(RDTech_OperationResult::Successful);
    r.ok = true;
    return r;
}

// RDController.cs:139
ActionResult RDPurchaseAll(const std::string& techID) {
    ActionResult r;
    std::vector<Node> nodes = LoadTree();
    const int i = FindNode(nodes, techID);
    if (i < 0) return r;
    Node& n = nodes[static_cast<size_t>(i)];
    const Purchase p = PurchaseSum(n);
    // the button: shown on a researched node with something to buy, enabled when the sum is affordable (RDController.cs:276)
    if (!n.tech.available || !p.any || p.count <= 0 ||
        !CurrencyModifierQuery::RunQuery(TransactionReasons::RnDPartPurchase, static_cast<float>(-p.cost), 0.0f, 0.0f).CanAfford())
        return r;
    for (const AvailablePart* ap : std::vector<const AvailablePart*>(n.tech.partsAssigned))
        if (!Contains(n.tech.partsPurchased, ap)) Purchase1(n, ap);
    r.ok = true;
    return r;
}

// PartListTooltipController.cs:316
ActionResult RDPurchasePart(const std::string& techID, const std::string& partName) {
    ActionResult r;
    std::vector<Node> nodes = LoadTree();
    const int i = FindNode(nodes, techID);
    const AvailablePart* ap = PartByName(partName);
    if (i < 0 || ap == nullptr) return r;
    Node& n = nodes[static_cast<size_t>(i)];
    if (!n.tech.available || !Contains(n.tech.partsAssigned, ap) || Contains(n.tech.partsPurchased, ap)) return r;
    if (!CurrencyModifierQuery::RunQuery(TransactionReasons::RnDPartPurchase, static_cast<float>(-ap->entryCost), 0.0f, 0.0f).CanAfford())
        return r;
    Purchase1(n, ap);
    r.ok = true;
    return r;
}

// ---- Science archive ---------------------------------------------------------------------------------------------------------------

// RDArchivesController.cs:441 CacheReportLists, :479 FilterReports, :496 OnReportListSort
RDArchiveView RDArchive(const RDArchiveFilter& filter) {
    RDArchiveView v;
    const std::vector<std::shared_ptr<ScienceSubject>> subjects = ResearchAndDevelopment::GetSubjects();
    v.total = static_cast<int>(subjects.size());
    for (const std::shared_ptr<ScienceSubject>& s : subjects) {
        RDReport r;
        r.id = s->id;
        r.title = s->title;
        ScienceUtil::GetExperimentFieldsFromScienceID(s->id, r.body, r.situation, r.biome);
        float num = f32store(fx(s->scientificValue) * fx(s->subjectValue) / fx(s->dataScale));
        r.value = f32store(fx(s->science) / fx(s->scienceCap));
        float num2 = s->science;
        if (SaveEnvironment::Current().loadedSceneIsGame) {
            const float gain = CurrentGame().Parameters->Career.ScienceGainMultiplier;
            num = f32store(fx(num) * fx(gain));
            num2 = f32store(fx(num2) * fx(gain));
        }
        r.data = num;
        r.science = num2;
        if (!filter.body.empty() && !Has(r.id, "@" + filter.body)) continue;
        if (!filter.experiment.empty() && !Has(r.id, filter.experiment + "@")) continue;
        if (!filter.situation.empty() && r.situation != filter.situation) continue;
        if (!filter.biome.empty() && r.biome != filter.biome) continue;
        v.reports.push_back(std::move(r));
    }
    const bool asc = filter.ascending;
    auto cmpF = [](float a, float b) { return a < b ? -1 : (a > b ? 1 : 0); };
    ksp::dotnet::ListSort(v.reports, [&](const RDReport& a, const RDReport& b) {
        const int title = ksp::dotnet::CompareCulture(a.title, b.title);
        int first = title, second = cmpF(a.value, b.value);
        if (filter.sortColumn == 1) first = cmpF(a.data, b.data), second = title;
        if (filter.sortColumn == 2) first = cmpF(a.value, b.value), second = title;
        if (filter.sortColumn == 3) first = cmpF(a.science, b.science), second = title;
        const int r = first != 0 ? first : second;  // RUIutils.cs:61 SortAscDescPrimarySecondary
        return asc ? r : -r;
    });
    v.foundText = Loc("#autoLOC_468662", {std::to_string(v.reports.size()), std::to_string(v.total)});
    return v;
}

// ---- Astronaut Complex ---------------------------------------------------------------------------------------------------------------

namespace {

int CrewLimit() {
    return GameVariables::Instance->GetActiveCrewLimit(ScenarioUpgradeableFacilities::GetFacilityLevel(SpaceCenterFacility::AstronautComplex));
}

float HireCost(int active) { return GameVariables::Instance->GetRecruitHireCost(active); }

CrewRow Row(CrewList list, const KerbalRoster::PCM& pcm) {
    CrewRow r;
    r.list = list;
    r.name = pcm->name().value_or("");
    // CrewListItem.cs:177 SetExperienceTrait (in SetXP): the trait is created when missing
    if (!pcm->experienceTrait) KerbalRoster::SetExperienceTrait(*pcm);
    if (pcm->experienceTrait) r.trait = Localizer::Format(pcm->experienceTrait->Title());
    r.type = static_cast<int>(pcm->type());
    r.level = pcm->experienceLevel;
    r.courage = pcm->courage;
    r.stupidity = pcm->stupidity;
    r.veteran = pcm->veteran;
    r.female = pcm->gender() == ProtoCrewMember_Gender::Female;
    return r;
}

}  // namespace

// AstronautComplex.cs:72
void AstronautOpen() { CurrentGame().CrewRoster->Update(Now()); }

AstronautComplexView AstronautComplex() {
    AstronautComplexView v;
    Game& game = CurrentGame();
    KerbalRoster& roster = *game.CrewRoster;
    v.activeCrew = roster.GetActiveCrewCount();
    v.crewLimit = CrewLimit();
    const bool unlocked = v.activeCrew < v.crewLimit;  // AstronautComplex.cs:322 UpdateCrewCounts
    // :90 CreateApplicantList
    for (const KerbalRoster::PCM& pcm : roster.Applicants()) {
        CrewRow r = Row(CrewList::Applicants, pcm);
        r.label = Loc("#autoLOC_445466");
        r.button = CrewButton::Hire;
        r.buttonEnabled = unlocked;
        v.rows.push_back(std::move(r));
    }
    // :100 CreateAvailableList
    for (ProtoCrewMember_KerbalType type : {ProtoCrewMember_KerbalType::Crew, ProtoCrewMember_KerbalType::Tourist}) {
        for (const KerbalRoster::PCM& pcm : roster.Kerbals(type, {ProtoCrewMember_RosterStatus::Available})) {
            CrewRow r = Row(CrewList::Available, pcm);
            if (pcm->type() != ProtoCrewMember_KerbalType::Tourist) {
                r.button = CrewButton::Sack;
                r.buttonEnabled = true;
                r.label = Loc("#autoLOC_445500");
            } else {
                r.label = Loc("#autoLOC_445505");
            }
            v.rows.push_back(std::move(r));
        }
    }
    // :129 CreateAssignedList (the seat's display name needs the internal model of the part: "#autoLOC_445437" as KSP without one)
    if (game.flightState) {
        for (const auto& pv : game.flightState->protoVessels) {
            if (pv->vesselType == VesselType::EVA) {
                if (pv->GetVesselCrew().empty()) continue;
                CrewRow r = Row(CrewList::Assigned, pv->GetVesselCrew()[0]);
                r.label = Loc("#autoLOC_445419");
                v.rows.push_back(std::move(r));
                continue;
            }
            for (const auto& part : pv->protoPartSnapshots) {
                for (const KerbalRoster::PCM& pcm : part->protoModuleCrew) {
                    CrewRow r = Row(CrewList::Assigned, pcm);
                    std::string title = part->partInfo != nullptr ? part->partInfo->title : std::string();
                    // RUIutils.CutString(title, 45, "...")
                    if (title.size() > 45) title = title.substr(0, 45) + "...";
                    r.label = Loc("#autoLOC_445441", {pv->GetDisplayName(), Loc("#autoLOC_445437"), title});
                    v.rows.push_back(std::move(r));
                }
            }
        }
    }
    // :119 CreateKiaList
    for (const KerbalRoster::PCM& pcm : roster.Kerbals(ProtoCrewMember_KerbalType::Crew,
                                         {ProtoCrewMember_RosterStatus::Dead, ProtoCrewMember_RosterStatus::Missing})) {
        CrewRow r = Row(CrewList::Lost, pcm);
        if (pcm->rosterStatus() == ProtoCrewMember_RosterStatus::Dead) {
            r.label = Loc("#autoLOC_445546");
        } else {
            r.label = Loc("#autoLOC_445551");
            r.button = CrewButton::Remove;
            r.buttonEnabled = true;
        }
        v.rows.push_back(std::move(r));
    }
    // :326
    if (unlocked)
        v.activeText = v.crewLimit < 2147483647 ? Loc("#autoLOC_445648", {std::to_string(v.activeCrew), std::to_string(v.crewLimit)})
                                                : Loc("#autoLOC_445652", {std::to_string(v.activeCrew)});
    else
        v.activeText = Loc("#autoLOC_445658", {"#ff5b00", std::to_string(v.activeCrew), std::to_string(v.crewLimit)});
    v.availableTab = Loc("#autoLOC_445662", {std::to_string(roster.GetAvailableCrewCount())});
    v.assignedTab = Loc("#autoLOC_445663", {std::to_string(roster.GetAssignedCrewCount())});
    const bool respawn = game.Parameters->Difficulty.MissingCrewsRespawn;
    v.lostTab = Loc("#autoLOC_445665",
                    {std::to_string(respawn ? roster.GetMissingCrewCount() : roster.GetKIACrewCount()), respawn ? "1" : "0"});
    // :353 UpdateCrewCosts
    v.hireCostShown = Funding::Instance != nullptr;
    const CurrencyModifierQuery q = CurrencyModifierQuery::RunQuery(TransactionReasons::CrewRecruited,
                                                                   f32store(0.0 - fx(HireCost(v.activeCrew))), 0.0f, 0.0f);
    v.hireCost = -static_cast<double>(q.GetTotal(Currency::Funds));
    v.hireCostText = unlocked ? Loc("#autoLOC_445682", {q.GetCostLine()}) : Loc("#autoLOC_445678", {"#fefefe", q.GetCostLine()});
    return v;
}

// AstronautComplex.cs:261 Vbutton, :298 HireRecruit
ActionResult AstronautHire(const std::string& name) {
    ActionResult r;
    KerbalRoster& roster = *CurrentGame().CrewRoster;
    KerbalRoster::PCM pcm;
    for (const KerbalRoster::PCM& a : roster.Applicants())
        if (a->name().value_or("") == name) pcm = a;
    if (!pcm) return r;
    const int active = roster.GetActiveCrewCount();
    if (!CurrencyModifierQuery::RunQuery(TransactionReasons::CrewRecruited, f32store(0.0 - fx(HireCost(active))), 0.0f, 0.0f)
             .CanAfford([&](Currency c) { r.message = Loc("#autoLOC_445572", {Desc(c)}); }))
        return r;
    if (!(active < CrewLimit())) return r;
    roster.HireApplicant(pcm);
    r.ok = true;
    return r;
}

// AstronautComplex.cs:273 Xbutton_AvailableCrew, :282 Xbutton_MIA
ActionResult AstronautDismiss(const std::string& name) {
    ActionResult r;
    KerbalRoster& roster = *CurrentGame().CrewRoster;
    for (const KerbalRoster::PCM& pcm : roster.Kerbals(ProtoCrewMember_KerbalType::Crew, {ProtoCrewMember_RosterStatus::Available})) {
        if (pcm->name().value_or("") != name) continue;
        roster.SackAvailable(pcm);
        r.ok = true;
        return r;
    }
    for (const KerbalRoster::PCM& pcm : roster.Kerbals(ProtoCrewMember_KerbalType::Crew, {ProtoCrewMember_RosterStatus::Missing})) {
        if (pcm->name().value_or("") != name) continue;
        roster.RemoveMIA(pcm);
        r.ok = true;
        return r;
    }
    return r;
}

// ---- Mission Control -----------------------------------------------------------------------------------------------------------------

namespace {

using Contracts::Contract;
using Contracts::ContractParameter;
using Contracts::ContractSystem;

std::string Money(float v) { return career::FormatNumber(v, "N0"); }
std::string Money(double v) { return career::FormatNumber(v, "N0"); }

struct Colour {
    const char* hex;
};
// RichTextUtil.cs:5-15
constexpr Colour kTitle{"ED8B0B"}, kAdvance{"EDED8B"}, kAwards{"8BED8B"}, kPenalty{"ED0B0B"}, kParams{"BEC2AE"};

std::string Param(Colour c, const std::string& title, const std::string& value, int lines = 2) {  // RichTextUtil.cs:32
    return std::string("<b><color=#") + c.hex + ">" + title + ":</color></b> " + value + std::string(static_cast<size_t>(lines), '\n');
}
std::string Title(const std::string& title) { return std::string("<b><color=#") + kTitle.hex + ">" + title + "</color></b>\n\n"; }  // :17

// KSPRichTextUtil.cs:3 / :8 / :13
std::string DateCompact(double value) {
    if (GameSettings::SHOW_DEADLINES_AS_DATES) return KSPUtil::PrintDate(value, true, true);
    return KSPUtil::PrintDateDeltaCompact(Now() - value, true, true, true);
}
std::string TextDateCompact(const std::string& title, double value) { return Param(kParams, title, DateCompact(value)); }
std::string TextDurationCompact(const std::string& title, double value) {
    return Param(kParams, title, GameSettings::SHOW_DEADLINES_AS_DATES ? KSPUtil::PrintDate(Now() + value, true, true)
                                                                      : KSPUtil::PrintDateDeltaCompact(0.0 - value, true, true, true));
}

constexpr const char* kFunds = "<color=#B4D455><sprite=\"CurrencySpriteAsset\" name=\"Funds\" tint=1>  ";
constexpr const char* kSci = "<color=#6DCFF6><sprite=\"CurrencySpriteAsset\" name=\"Science\" tint=1> ";
constexpr const char* kRep = "<color=#E0D503><sprite=\"CurrencySpriteAsset\" name=\"Reputation\" tint=1> ";

// one currency of a rich-text line: "<open><sign><value + delta> <delta text><close>", or the delta alone when there is no value
std::string Line(const char* open, const std::string& sign, const CurrencyModifierQuery& q, Currency c, double value, bool hasValue,
                 bool isFloat, const char* close) {
    const std::string delta = q.GetEffectDeltaText(c, "N0", CurrencyModifierQuery::TextStyling::OnGUI);
    if (hasValue) {
        const std::string total = isFloat ? Money(f32store(fx(q.GetEffectDelta(c)) + fx(static_cast<float>(value))))
                                          : Money(static_cast<double>(q.GetEffectDelta(c)) + value);
        return std::string(open) + sign + total + " " + delta + close;
    }
    if (q.GetEffectDelta(c) != 0.0f) return std::string(open) + sign + delta + close;
    return {};
}

// Contract.cs:1112 MissionParameter
std::string MissionParameter(ContractParameter& p, int indent) {
    const std::string tabs(static_cast<size_t>(indent), '\t');
    std::string text = std::string("<b><color=#") + kParams.hex + ">" + tabs + p.Title() + ":</color></b> " + Desc(p.State()) + "\n";
    CurrencyModifierQuery q = CurrencyModifierQuery::RunQuery(TransactionReasons::ContractReward, static_cast<float>(p.FundsCompletion),
                                                              p.ScienceCompletion, p.ReputationCompletion);
    std::string t = Line(kFunds, "", q, Currency::Funds, p.FundsCompletion, p.FundsCompletion != 0.0, false, "  </color>");
    t += Line(kSci, "", q, Currency::Science, p.ScienceCompletion, p.ScienceCompletion != 0.0f, true, "  </color>");
    t += Line(kRep, "", q, Currency::Reputation, p.ReputationCompletion, p.ReputationCompletion != 0.0f, true, "  </color>");
    if (!t.empty()) text += Loc("#autoLOC_266732", {kAwards.hex, tabs + "\t", t});
    q = CurrencyModifierQuery::RunQuery(TransactionReasons::ContractPenalty, static_cast<float>(p.FundsFailure), 0.0f, p.ReputationFailure);
    t = Line(kFunds, "-", q, Currency::Funds, p.FundsFailure,
             p.FundsFailure + static_cast<double>(q.GetEffectDelta(Currency::Funds)) != 0.0, false, "  </color>");
    t += Line(kSci, "", q, Currency::Science, 0.0, false, true, "  </color>");
    t += Line(kRep, "-", q, Currency::Reputation, p.ReputationFailure,
              f32store(fx(p.ReputationFailure) + fx(q.GetEffectDelta(Currency::Reputation))) != 0.0f, true, "  </color>");
    if (!t.empty()) text += Loc("#autoLOC_266766", {kAwards.hex, tabs + "\t", t});
    for (int i = 0; i < p.ParameterCount(); ++i) text += MissionParameter(*p.GetParameter(i), indent + 1);
    return text;
}

// Contract.cs:1092 ParameterNotes
std::string ParameterNotes(ContractParameter& p) {
    std::string text = p.Notes();
    if (!text.empty()) text += "\n";
    for (int i = 0; i < p.ParameterCount(); ++i) text += ParameterNotes(*p.GetParameter(i));
    return text;
}

// Contract.cs:950 MissionControlTextRich
std::string MissionText(Contract& c) {
    std::string text = Title(Loc("#autoLOC_266514"));
    text += "<color=#CCCCCC>" + c.Description() + "</color>\n\n";
    text += "<b>" + c.Synopsys() + "</b>\n\n";
    text += Param(kParams, Loc("#autoLOC_266518"), Desc(c.Prestige()));
    if (c.ContractState() == Contract::State::Active) {
        text += Param(kParams, Loc("#autoLOC_266539"), KSPUtil::PrintDateNew(c.DateAccepted(), true));
        if (c.DateDeadline() != 0.0) text += TextDateCompact(Loc("#autoLOC_266542"), c.DateDeadline());
    } else if (c.ContractState() == Contract::State::Offered) {
        if (c.DateExpire() != 0.0) text += TextDateCompact(Loc("#autoLOC_266526"), c.DateExpire());
        if (c.DateDeadline() != 0.0)
            text += TextDateCompact(Loc("#autoLOC_266530"), c.DateDeadline());
        else if (c.TimeDeadline != 0.0)
            text += TextDurationCompact(Loc("#autoLOC_266534"), c.TimeDeadline);
    }
    if (c.ParameterCount() > 0) {
        text += Title(Loc("#autoLOC_266553"));
        std::string notes = c.Notes();
        for (int i = 0; i < c.ParameterCount(); ++i) notes += ParameterNotes(*c.GetParameter(i));
        if (!notes.empty()) text += notes + "\n";
        for (int i = 0; i < c.ParameterCount(); ++i) text += MissionParameter(*c.GetParameter(i), 0) + "\n";
    }
    text += Title(Loc("#autoLOC_266566"));
    std::string advance, award, penalty;
    CurrencyModifierQuery q =
        CurrencyModifierQuery::RunQuery(TransactionReasons::ContractAdvance, static_cast<float>(c.FundsAdvance), 0.0f, 0.0f);
    advance += Line(kFunds, "", q, Currency::Funds, c.FundsAdvance, c.FundsAdvance != 0.0, false, "   </color>");
    advance += Line(kSci, "", q, Currency::Science, 0.0, false, true, "   </color>");
    advance += Line(kRep, "", q, Currency::Reputation, 0.0, false, true, "   </color>");
    q = CurrencyModifierQuery::RunQuery(TransactionReasons::ContractReward, static_cast<float>(c.FundsCompletion), c.ScienceCompletion,
                                        c.ReputationCompletion);
    award += Line(kFunds, "", q, Currency::Funds, c.FundsCompletion, c.FundsCompletion != 0.0, false, "  </color>");
    award += Line(kSci, "", q, Currency::Science, c.ScienceCompletion, c.ScienceCompletion != 0.0f, true, "  </color>");
    award += Line(kRep, "", q, Currency::Reputation, c.ReputationCompletion, c.ReputationCompletion != 0.0f, true, "  </color>");
    q = CurrencyModifierQuery::RunQuery(TransactionReasons::ContractPenalty, static_cast<float>(c.FundsFailure), 0.0f, c.ReputationFailure);
    // KSP as written: a funds penalty that is only a modifier's delta goes to the awards, a science delta to the advances
    if (c.FundsFailure != 0.0)
        penalty += Line(kFunds, "-", q, Currency::Funds, c.FundsFailure, true, false, "  </color>");
    else
        award += Line(kFunds, "-", q, Currency::Funds, 0.0, false, false, "  </color>");
    advance += Line(kSci, "", q, Currency::Science, 0.0, false, true, "   </color>");
    if (c.ReputationFailure != 0.0f)
        penalty += Line(kRep, "-", q, Currency::Reputation, c.ReputationFailure, true, true, "  </color>");
    else
        award += Line(kRep, "-", q, Currency::Reputation, 0.0, false, true, "  </color>");
    if (!advance.empty()) text += Param(kAdvance, Loc("#autoLOC_266649"), advance);
    if (!award.empty()) text += Param(kAwards, Loc("#autoLOC_266651"), award);
    if (c.CanBeFailed() && !penalty.empty()) text += Param(kPenalty, Loc("#autoLOC_266653"), penalty);
    const float declined = CurrentGame().Parameters->Career.RepLossDeclined;
    if (c.CanBeDeclined() && declined > 0.0f)
        text += Param(kPenalty, Loc("#autoLOC_266656"), "<color=#E0D503><sprite=\"CurrencySpriteAsset\" name=\"Reputation\" tint=1>-" +
                                                            ksp::dotnet::FormatSingleG(declined) + "  </color>");
    return text + "\n";
}

Contract* FindContract(const std::string& guid) {
    ContractSystem* cs = ContractSystem::Instance;
    if (cs == nullptr) return nullptr;
    for (auto* list : {&cs->Contracts(), &cs->ContractsFinished()})
        for (auto& c : *list)
            if (c && c->ContractGuid().ToString() == guid) return c.get();
    return nullptr;
}

// List<Contract>.Sort over unique_ptr elements: ListSort on the pointers (the same comparisons), then the list in that order
void SortContracts(std::vector<std::unique_ptr<Contract>>& list, const std::function<int(Contract&, Contract&)>& compare) {
    std::vector<Contract*> order;
    for (const auto& c : list) order.push_back(c.get());
    ksp::dotnet::ListSort(order, [&](Contract* a, Contract* b) { return compare(*a, *b); });
    for (auto& c : list) c.release();
    for (size_t i = 0; i < list.size(); ++i) list[i].reset(order[i]);
}

int ActiveLimit() {
    return GameVariables::Instance->GetActiveContractsLimit(ScenarioUpgradeableFacilities::GetFacilityLevel(SpaceCenterFacility::MissionControl));
}

}  // namespace

void InstallContractTexts() {
    Contracts::ContractRichText::provider = [](Contract& c, const std::string& kind, double, float) {
        return kind == "MissionControlTextRich" ? MissionText(c) : std::string();
    };
}

// MissionControl.cs:404 RebuildContractList, :378 RefreshUIControls, :206 UpdateInfoPanelContract
MissionControlView MissionControl(MissionDisplay display, MissionArchive archive) {
    MissionControlView v;
    ContractSystem* cs = ContractSystem::Instance;
    if (cs == nullptr) return v;
    v.activeCount = cs->GetActiveContractCount();
    v.limit = ActiveLimit();
    v.acceptEnabled = v.activeCount < v.limit;
    if (v.acceptEnabled)
        v.statsText = v.limit < 2147483647 ? Loc("#autoLOC_468173", {std::to_string(v.activeCount), std::to_string(v.limit)})
                                           : Loc("#autoLOC_468177", {std::to_string(v.activeCount)});
    else
        v.statsText = Loc("#autoLOC_468183", {"#f97306", std::to_string(v.activeCount), std::to_string(v.limit)});

    auto row = [&](Contract& c, const std::string& label) {
        ContractRow r;
        r.guid = c.ContractGuid().ToString();
        r.title = c.Title();
        r.label = label.empty() ? "<color=#fefa87>" + r.title + "</color>" : label;
        r.info = Loc("#autoLOC_467996") + r.title;
        if (c.Agent() != nullptr) {
            r.agent = c.Agent()->Title();
            r.agentLogo = c.Agent()->LogoURL();
            r.info += Loc("#autoLOC_468001") + r.agent;
        }
        r.state = static_cast<int>(c.ContractState());
        r.prestige = static_cast<int>(c.Prestige());
        r.fundsAdvance = c.FundsAdvance;
        r.fundsCompletion = c.FundsCompletion;
        r.fundsFailure = c.FundsFailure;
        r.scienceCompletion = c.ScienceCompletion;
        r.reputationCompletion = c.ReputationCompletion;
        r.reputationFailure = c.ReputationFailure;
        const Contract::State s = c.ContractState();
        if (s == Contract::State::Active) {
            r.canCancel = c.CanBeCancelled();
            if (c.DateDeadline() == 0.0) {
                r.dateText = Loc("#autoLOC_468018");
            } else {
                r.dateCaption = Loc("#autoLOC_468022");
                r.dateText = DateCompact(c.DateDeadline());
            }
        } else if (s != Contract::State::Completed && s != Contract::State::Failed && s != Contract::State::Cancelled) {
            r.dateCaption = s == Contract::State::Offered ? Loc("#autoLOC_468038") : Loc("#autoLOC_468036");
            if (c.DateExpire() == 0.0) {
                r.dateText = Loc("#autoLOC_468042", {r.dateCaption});
                r.dateCaption.clear();
            } else {
                r.dateText = DateCompact(c.DateExpire());
            }
            r.canAccept = s == Contract::State::Offered && v.acceptEnabled;
            r.canDecline = s == Contract::State::Offered && c.CanBeDeclined();
        }
        v.contracts.push_back(std::move(r));
        c.SetViewed(Contract::Viewed::Seen);  // MissionControl.cs:204 AddItem
    };

    auto byTitle = [](Contract& a, Contract& b, int first) { return first != 0 ? first : ksp::dotnet::CompareCulture(a.Title(), b.Title()); };
    if (display != MissionDisplay::Archive) {
        SortContracts(cs->Contracts(), [&](Contract& a, Contract& b) {
            return byTitle(a, b, static_cast<int>(a.Prestige()) - static_cast<int>(b.Prestige()));
        });
        const Contract::State want = display == MissionDisplay::Available ? Contract::State::Offered : Contract::State::Active;
        for (auto& c : cs->Contracts())
            if (c->ContractState() == want) row(*c, {});
        return v;
    }
    SortContracts(cs->ContractsFinished(), [&](Contract& a, Contract& b) {
        return byTitle(a, b, a.DateFinished() < b.DateFinished() ? -1 : (a.DateFinished() > b.DateFinished() ? 1 : 0));
    });
    for (auto& c : cs->ContractsFinished()) {
        const Contract::State s = c->ContractState();
        auto label = [&](const char* colour, const char* tag, const char* gap) {
            return std::string("<color=") + colour + ">" + Loc(tag) + gap + "</color> <color=#fefa87>" + c->Title() + "</color>";
        };
        const bool all = archive == MissionArchive::All;
        if (s == Contract::State::Completed && (all || archive == MissionArchive::Completed))
            row(*c, label("#00ff00", "#autoLOC_468222", " "));
        else if ((s != Contract::State::Failed && s != Contract::State::DeadlineExpired) || (!all && archive != MissionArchive::Failed)) {
            if (s == Contract::State::Cancelled && (all || archive == MissionArchive::Cancelled))
                row(*c, label("#aaaaaa", "#autoLOC_468233", ""));
        } else {
            row(*c, label("#ff0000", s == Contract::State::Failed ? "#autoLOC_468227" : "#autoLOC_468229", ""));
        }
    }
    return v;
}

std::string MissionDetails(const std::string& guid) {
    Contract* c = FindContract(guid);
    if (c == nullptr) return {};
    c->SetViewed(Contract::Viewed::Read);  // MissionControl.cs:280
    return MissionText(*c);
}

std::string MissionAgentDetails(const std::string& guid) {
    Contract* c = FindContract(guid);
    return c != nullptr && c->Agent() != nullptr ? c->Agent()->DescriptionRich() : std::string();
}

// MissionControl.cs:126
ActionResult MissionAccept(const std::string& guid) {
    ActionResult r;
    Contract* c = FindContract(guid);
    ContractSystem* cs = ContractSystem::Instance;
    if (c == nullptr || c->ContractState() != Contract::State::Offered || cs->GetActiveContractCount() >= ActiveLimit()) return r;
    r.ok = c->Accept();
    return r;
}
ActionResult MissionDecline(const std::string& guid) {
    ActionResult r;
    Contract* c = FindContract(guid);
    if (c == nullptr || c->ContractState() != Contract::State::Offered || !c->CanBeDeclined()) return r;
    r.ok = c->Decline();
    return r;
}
ActionResult MissionCancel(const std::string& guid) {
    ActionResult r;
    Contract* c = FindContract(guid);
    if (c == nullptr || c->ContractState() != Contract::State::Active || !c->CanBeCancelled()) return r;
    r.ok = c->Cancel();
    return r;
}

// ---- Administration ------------------------------------------------------------------------------------------------------------------

namespace {

Strategies::Strategy* FindStrategy(const std::string& name) {
    Strategies::StrategySystem* s = Strategies::StrategySystem::Instance();
    if (s == nullptr) return nullptr;
    for (auto& st : s->Strategies())
        if (st->Config() != nullptr && st->Config()->Name() == name) return st.get();
    return nullptr;
}

int CountActive() {
    Strategies::StrategySystem* s = Strategies::StrategySystem::Instance();
    const int max = CareerEnvironment::Current().administration.MaxActiveStrategies;
    int n = 0;
    if (s != nullptr)
        for (auto& st : s->Strategies())
            if (n < max && st->IsActive()) ++n;  // Administration.cs:262 CreateActiveStratList
    return n;
}

void RefreshAdministration() {
    const float level = ScenarioUpgradeableFacilities::GetFacilityLevel(SpaceCenterFacility::Administration);
    CareerEnvironment::AdministrationState& a = CareerEnvironment::Current().administration;
    a.MaxActiveStrategies = GameVariables::Instance->GetActiveStrategyLimit(level);
    a.MaxStrategyCommitLevel = GameVariables::Instance->GetStrategyCommitRange(level);
    a.ActiveStrategyCount = CountActive();
}

StrategyRow MakeRow(Strategies::Strategy& s) {
    StrategyRow r;
    r.name = s.Config()->Name();
    r.title = s.Title();
    r.department = s.DepartmentName();
    r.description = s.Description();
    r.effect = s.Effect();
    r.icon = s.Config()->IconString();
    r.active = s.IsActive();
    r.hasSlider = s.HasFactorSlider() && !s.IsActive();
    r.factor = s.Factor();
    r.initialCostFunds = s.InitialCostFunds();
    r.initialCostScience = s.InitialCostScience();
    r.initialCostReputation = s.InitialCostReputation();
    std::string reason;
    if (r.active) {
        r.canDeactivate = s.CanBeDeactivated(reason);
    } else {
        r.canActivate = s.CanBeActivated(reason);
    }
    r.reason = reason;
    return r;
}

}  // namespace

// Administration.cs Awake: the counters of the facility's level (read at every use: the saved levels arrive with the scenario modules)
void AdministrationOpen() {
    CareerEnvironment::AdministrationState& a = CareerEnvironment::Current().administration;
    a.present = true;
    RefreshAdministration();
    a.RedrawPanels = [] { RefreshAdministration(); };
}

void AdministrationClose() { CareerEnvironment::Current().administration = CareerEnvironment::AdministrationState{}; }

AdministrationView Administration() {
    AdministrationView v;
    Strategies::StrategySystem* s = Strategies::StrategySystem::Instance();
    if (s == nullptr || !CareerEnvironment::Current().administration.present) return v;
    CareerEnvironment::AdministrationState& a = CareerEnvironment::Current().administration;
    RefreshAdministration();
    v.activeCount = a.ActiveStrategyCount;
    v.maxActive = a.MaxActiveStrategies;
    v.maxCommit = a.MaxStrategyCommitLevel;
    v.activeText = Loc("#autoLOC_439627", {std::to_string(v.activeCount), std::to_string(v.maxActive)});
    for (auto& d : s->Departments()) {
        v.departments.push_back({d->Name(), d->Title(), d->Description(), d->HeadName(), d->AvatarString(), d->ColorString()});
        for (Strategies::Strategy* st : s->GetStrategies(d->Name())) v.strategies.push_back(MakeRow(*st));
    }
    return v;
}

// Administration.cs:310 SetSelectedStrategy, :430 OnSliderCommitmentValueChanged
ActionResult AdministrationSelect(const std::string& strategy, float factor, StrategyRow& out) {
    ActionResult r;
    Strategies::Strategy* s = FindStrategy(strategy);
    if (s == nullptr || !CareerEnvironment::Current().administration.present) return r;
    RefreshAdministration();
    if (factor >= 0.0f && s->HasFactorSlider() && !s->IsActive()) s->SetFactor(std::min(factor, 1.0f));
    out = MakeRow(*s);
    r.ok = true;
    return r;
}

// Administration.cs:356 BtnInputAccept("accept") -> OnAcceptConfirm (the confirmation dialog is the shell's)
ActionResult AdministrationActivate(const std::string& strategy, float factor) {
    ActionResult r;
    StrategyRow row;
    if (!AdministrationSelect(strategy, factor, row).ok) return r;
    r.message = row.reason;
    if (!row.canActivate) return r;
    r.ok = FindStrategy(strategy)->Activate();
    CareerEnvironment::Current().administration.ActiveStrategyCount = CountActive();
    return r;
}

ActionResult AdministrationDeactivate(const std::string& strategy) {
    ActionResult r;
    Strategies::Strategy* s = FindStrategy(strategy);
    if (s == nullptr || !s->IsActive()) return r;
    if (!s->CanBeDeactivated(r.message)) return r;
    r.ok = s->Deactivate();
    CareerEnvironment::Current().administration.ActiveStrategyCount = CountActive();
    return r;
}

// ---- Facility context menu -------------------------------------------------------------------------------------------------------------

// KSCFacilityContextMenu.cs:215 OnFacilityValuesModified
FacilityView FacilityMenu(const std::string& facilityName, SpaceCenterBuilding* host) {
    FacilityView v;
    v.id = facilityName;
    v.name = facilityName;
    for (const auto& m : ksp::dotnet::EnumTraits<SpaceCenterFacility>::members)
        if (facilityName == m.name) v.name = ScenarioUpgradeableFacilities::GetFacilityName(m.value);
    if (host == nullptr) return v;
    v.hasFacility = host->Facility() != nullptr;
    v.damage = host->GetStructureDamage();
    const std::string damageLevel = SpaceCenterBuilding::GetStructureDamageLevel(v.damage);
    const CurrencyModifierQuery repair = CurrencyModifierQuery::RunQuery(TransactionReasons::StructureRepair,
                                                                        f32store(0.0 - fx(host->GetRepairsCost())), 0.0f, 0.0f);
    v.repairCost = f32store(0.0 - fx(repair.GetTotal(Currency::Funds)));
    float upgrade = 0.0f;
    if (v.hasFacility) {
        upgrade = host->Facility()->GetUpgradeCost();
        v.level = host->Facility()->FacilityLevel();
        v.maxLevel = host->Facility()->MaxLevel();
        v.levelText = host->Facility()->GetLevelText();
        v.nextLevelText = host->Facility()->GetNextLevelText();
    }
    const CurrencyModifierQuery q =
        CurrencyModifierQuery::RunQuery(TransactionReasons::StructureConstruction, f32store(0.0 - fx(upgrade)), 0.0f, 0.0f);
    v.upgradeCost = f32store(0.0 - fx(q.GetTotal(Currency::Funds)));
    v.levelField = Loc("#autoLOC_475323", {std::to_string(v.level + 1)});
    if (!v.hasFacility) {
        v.upgradeText = {};
    } else if (v.level != v.maxLevel) {
        v.upgradeEnabled = true;
        v.upgradeText = Loc("#autoLOC_475331", {q.GetCostLine(true, true, true, false, "\n")});
    } else {
        v.upgradeText = Loc("#autoLOC_475336");
    }
    v.operational = host->Operational();
    if (v.operational) {
        v.enterEnabled = true;
        v.statusText = v.damage > 0.0f ? Loc("#autoLOC_475347") + " " + Loc("#autoLOC_257237") + " (" + damageLevel + " " +
                                             Loc("#autoLOC_6002247") + ")"
                                       : Loc("#autoLOC_475351");
    } else {
        v.statusText = Loc("#autoLOC_475380", {"#f97306"});
    }
    if (v.repairCost == 0.0f) {
        v.repairText = v.damage > 0.0f ? Loc("#autoLOC_6002248") : Loc("#autoLOC_475425");
    } else {
        v.repairEnabled = true;
        const char* colour = "#d8dcd6";
        if (Funding::Instance != nullptr)
            colour = static_cast<double>(v.repairCost) < Funding::Instance->Funds() ? "#B4D455" : "#f97306";
        v.repairText = Funding::Instance != nullptr ? Loc("#autoLOC_475433", {colour, repair.GetCostLine(true, true, true, false, "\n")})
                                                    : Loc("#autoLOC_6002249");
    }
    return v;
}

// SpaceCenterBuilding.cs:828 (the button is disabled at the highest level; the funds check and its message are the building's)
ActionResult FacilityUpgrade(SpaceCenterBuilding& b) {
    ActionResult r;
    if (b.Facility() == nullptr) return r;
    const int before = b.Facility()->FacilityLevel();
    auto saved = SpaceCenterUI::screenMessage;
    SpaceCenterUI::screenMessage = [&](const std::string& text) { r.message = text; };
    b.UpgradeFacility(Funding::Instance != nullptr);
    SpaceCenterUI::screenMessage = saved;
    r.ok = b.Facility()->FacilityLevel() == before + 1;
    return r;
}

ActionResult FacilityRepair(SpaceCenterBuilding& b) {
    ActionResult r;
    if (b.GetRepairsCost() == 0.0f) return r;
    auto saved = SpaceCenterUI::screenMessage;
    SpaceCenterUI::screenMessage = [&](const std::string& text) { r.message = text; };
    b.RepairFacility(Funding::Instance != nullptr);
    SpaceCenterUI::screenMessage = saved;
    r.ok = r.message.empty();
    return r;
}

}  // namespace ksp::ui::sc
