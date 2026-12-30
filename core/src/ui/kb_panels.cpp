// WP-43d: see ksp/ui/kb_panels.hpp. C# paths are relative to decompiled/KSP-Decompiled/Assembly-CSharp/KSP/UI/Screens/.
#include "ksp/ui/kb_panels.hpp"

#include <algorithm>
#include <cmath>

#include "ksp/career/format.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/commnet/comm_net_vessel.hpp"
#include "ksp/commnet/comm_network.hpp"
#include "ksp/commnet/commnet_scene.hpp"
#include "ksp/dotnet/collections.hpp"
#include "ksp/dotnet/enum.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/dotnet/text.hpp"
#include "ksp/dotnet/utf16.hpp"
#include "ksp/kerbals/experience.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/modules/misc_modules.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/resources/part_resource_library.hpp"
#include "ksp/resources/planetary_resources.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/save/proto_vessel.hpp"
#include "ksp/space_center/high_logic.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/util/enum_extensions.hpp"
#include "ksp/util/ksp_util.hpp"
#include "ksp/vessel/discovery_info.hpp"
#include "ksp/vessel/vessel.hpp"
#include "kspcore/kspcore_panels.h"

namespace ksp::ui {

namespace {

using KSP::Localization::Localizer;

std::string Loc(const char* tag) { return Localizer::Format(tag); }
std::string Loc(const char* tag, const std::string& a) { return Localizer::Format(tag, std::vector<std::string>{a}); }
std::string Green(const std::string& s) { return "<color=#c8d782>" + s + "</color>"; }
std::string Teal(const std::string& s) { return "<color=#b8f4d1>" + s + "</color>"; }
std::string Num(double v, const char* format) { return career::LocalizeNumber(v, format); }

struct Rows {
    std::vector<KbRow> rows;
    KbRow& Add(int kind, std::string label, std::string value = std::string()) {
        KbRow r;
        r.kind = kind;
        r.label = std::move(label);
        r.value = std::move(value);
        rows.push_back(std::move(r));
        return rows.back();
    }
    void Section(std::string header) { Add(KSPCORE_KB_ROW_SECTION, std::move(header)); }
    void Pair(std::string key, std::string value) { Add(KSPCORE_KB_ROW_PAIR, std::move(key), std::move(value)); }
};

// RUIutils.cs:23 (lengths in UTF-16 units)
std::string CutString(const std::string& s, int length, const char* add) {
    const std::u16string w = dotnet::ToUtf16(s);
    if (static_cast<int>(w.size()) <= length) return s;
    return dotnet::FromUtf16(w.substr(0, static_cast<size_t>(length) - std::u16string_view(dotnet::ToUtf16(add)).size())) + add;
}

std::string Lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

std::string Upper(const std::string& s) {
    std::u16string w = dotnet::ToUtf16(s);
    for (char16_t& c : w) c = dotnet::CharToUpper(c);
    return dotnet::FromUtf16(w);
}

// Vessel.cs:703 (the Description tags of Situations, Vessel.cs:25, are spelled "#autoLoc_")
std::string SituationString(const Vessel& v) {
    switch (v.situation) {
        case Vessel::Situations::SUB_ORBITAL: return Loc("#autoLoc_6002165");
        case Vessel::Situations::FLYING: return Loc("#autoLoc_6002164");
        case Vessel::Situations::LANDED: return Loc("#autoLoc_6002161");
        case Vessel::Situations::SPLASHED: return Loc("#autoLoc_6002162");
        case Vessel::Situations::PRELAUNCH: return Loc("#autoLoc_6002163");
        default: return Loc("#autoLoc_6002169");
    }
}

bool OnGround(const Vessel& v) {
    return v.situation == Vessel::Situations::LANDED || v.situation == Vessel::Situations::PRELAUNCH ||
           v.situation == Vessel::Situations::SPLASHED;
}

// GetUnloadedVesselMass, KnowledgeBase.cs:202
double UnloadedVesselMass(const Vessel& v) {
    double mass = 0.0;
    const auto& parts = v.protoVessel->protoPartSnapshots;
    for (size_t i = parts.size(); i-- > 0;) {
        mass += static_cast<double>(parts[i]->mass);
        for (size_t k = parts[i]->resources.size(); k-- > 0;) {
            const ProtoPartResourceSnapshot* r = parts[i]->resources[k].get();
            if (r != nullptr && r->definition != nullptr) mass += static_cast<double>(r->definition->density()) * r->amount;
        }
    }
    return mass;
}

// the flag branch of CreateVesselInfoList (KbApp_VesselInfo.cs:83)
void FlagRows(Rows& out, Vessel& v) {
    std::string url, placedBy;
    if (v.loaded && v.rootPart != nullptr) {
        url = v.rootPart->fields.flagURL.value_or("");
        if (PartModule* m = v.rootPart->FindModuleOfClass("FlagSite")) placedBy = m->Get<std::string>("placedBy");
    } else if (v.protoVessel != nullptr && !v.protoVessel->protoPartSnapshots.empty()) {
        const ProtoPartSnapshot& p = *v.protoVessel->protoPartSnapshots[0];
        url = p.flagURL;
        for (size_t i = p.modules.size(); i-- > 0;) {
            if (p.modules[i]->moduleName != std::optional<std::string>("FlagSite")) continue;
            const std::string* value = p.modules[i]->moduleValues->GetValuePtr("placedBy");
            placedBy = value != nullptr ? *value : std::string();
            break;
        }
    }
    if (url.empty())
        out.Add(KSPCORE_KB_ROW_BOX, "<color=#e6752a>Flag:</color>").icon = "flag";
    else
        out.Add(KSPCORE_KB_ROW_FLAG, "", url);
    out.Pair(Loc("#autoLOC_463422"), Green(placedBy));
    out.Pair(Loc("#autoLOC_7003415"), Green(KSPUtil::PrintDate(v.launchTime, false)));
}

// UpdateCommNet, KbApp_VesselInfo.cs:300
void CommNetRows(Rows& out, Vessel& v) {
    out.Section(Loc("#autoLOC_463541"));
    std::string destination, distance, strength, signal;
    CommNet::CommNetVessel* connection = v.connection;
    if (connection != nullptr) {
        if (connection->IsConnected) {
            const CommNet::CommPath& path = connection->ControlPath();
            const std::shared_ptr<CommNet::CommLink> first = path.FirstLink();
            static const char* const kColor[] = {"grey", "red", "orange", "yellow", "green"};  // CommNet/SignalStrengthColor.cs
            const auto color = [&](CommNet::SignalStrength s) { return std::string(kColor[static_cast<int>(s)]); };
            destination = Green(Localizer::Format(first->end()->displayName()));
            distance = Green(KSPUtil::PrintSI(first->cost, Loc("#autoLOC_7001411")));
            strength = "<color=" + color(first->signal) + ">" + Num(first->signalStrength(), "F2") + "</color>";
            signal = "<color=" + color(path.signal()) + ">" + Num(path.signalStrength(), "F2") + "</color>";
        } else {
            destination = distance = strength = signal = Green("-");
        }
    }
    out.Pair(Loc("#autoLOC_463525"), destination);
    out.Pair(Loc("#autoLOC_463529"), distance);
    out.Pair(Loc("#autoLOC_463533"), strength);
    out.Pair(Loc("#autoLOC_463537"), signal);
}

}  // namespace

// CreateVesselInfoList (KbApp_VesselInfo.cs:83) and the values UpdateVesselInfoList keeps it at (:255)
std::vector<KbRow> VesselInfoRows(Vessel& v) {
    Rows out;
    out.Add(KSPCORE_KB_ROW_NAME, CutString(v.GetDisplayName(), 20, ".."));
    const bool flag = v.vesselType == VesselType::Flag;
    if (flag) {
        out.Section(Loc("#autoLOC_463378"));
        FlagRows(out, v);
    } else {
        out.Section(Loc("#autoLOC_463431"));
        out.Add(KSPCORE_KB_ROW_BOX, "<color=#e6752a>" + util::displayDescription(v.vesselType) + ":</color>").icon =
            Lower(dotnet::EnumToString(v.vesselType));
        std::string count, mass;
        if (v.loaded) {
            count = Green(std::to_string(v.Parts().size()));
            mass = Loc("#autoLOC_463597", career::FormatNumber(v.GetTotalMass(), "0.##"));
        } else if (v.protoVessel != nullptr) {
            count = Green(std::to_string(v.protoVessel->protoPartSnapshots.size()));
            mass = Green(Num(UnloadedVesselMass(v), "0.##") + Loc("#autoLOC_7001407"));
        }
        out.Pair(Loc("#autoLOC_900655"), count);
        out.Pair(Loc("#autoLOC_900654"), mass);
        out.Pair(Loc("#autoLOC_463444"), Green(Loc("#autoLOC_7001301", v.mainBody()->displayName())));
        out.Pair(Loc("#autoLOC_463448"), Green(SituationString(v)));
        out.Pair(Loc("#autoLOC_463452"), Green(KSPUtil::PrintTimeCompact(v.missionTime, true)));
    }
    if (!OnGround(v) && !flag) {
        out.Section(Loc("#autoLOC_463486"));
        out.Pair(Loc("#autoLOC_463489"), Loc("#autoLOC_463614", career::FormatNumber(v.orbit().GetRelativeVel().magnitude(), "0.0")));
        out.Pair(Loc("#autoLOC_463493"), Loc("#autoLOC_463615", career::FormatNumber(v.orbit().altitude, "N0")));
        if (HighLogic::LoadedSceneIsFlight) {
            out.Section("<color=#e6752a>" + Loc("#autoLOC_443343") + "</color>");
            const double brake = FlightGlobals::GetDisplaySpeed() / v.specificAcceleration;
            std::string accel = Green(Loc("#autoLOC_7003285")), time = accel;
            if (!std::isinf(brake)) {
                accel = Loc("#autoLOC_463622", career::FormatNumber(v.specificAcceleration, "0.0"));
                time = Green(KSPUtil::PrintTime(brake, 2, false));
            }
            out.Pair(Loc("#autoLOC_7003413"), accel);
            out.Pair(Loc("#autoLOC_7003414"), time);
        }
    } else {
        out.Section(Loc("#autoLOC_463464"));
        if (flag) out.Pair(Loc("#autoLOC_463470"), Green(Localizer::Format(v.mainBody()->displayName())));
        out.Pair(Loc("#autoLOC_463474"), Green(KSPUtil::PrintLatitude(v.latitude)));
        out.Pair(Loc("#autoLOC_463478"), Green(KSPUtil::PrintLongitude(ResourceUtilities::clampLon(v.longitude))));
    }
    if (CommNet::CommNetScenario::Instance() != nullptr) CommNetRows(out, v);
    return out.rows;
}

// CreateVesselCrewList, KbApp_VesselCrew.cs:47
std::vector<KbRow> VesselCrewRows(Vessel& v, const KbSeams& seams) {
    Rows out;
    out.Add(KSPCORE_KB_ROW_NAME, CutString(v.GetDisplayName(), 20, ".."));
    if (v.state == Vessel::State::DEAD) return out.rows;
    const auto item = [&](ProtoCrewMember& pcm, const std::string& seat) {  // SetupKerbalItem, :116
        KbRow& r = out.Add(KSPCORE_KB_ROW_CREW, pcm.name().value_or(std::string()), seat);
        const bool female = pcm.gender() == ProtoCrewMember::Gender::Female;
        r.icon = std::string("kerbalicon_suit") + (pcm.veteran ? "_orange" : "") + (female ? "_female" : "");
        r.extra = pcm.experienceTrait != nullptr ? Localizer::Format(pcm.experienceTrait->Title()) : std::string();
        r.number = static_cast<double>(pcm.experienceLevel);
    };
    if (v.isEVA()) {
        out.Section(Loc("#autoLOC_6001968"));
        const auto& crew = v.GetVesselCrew();
        if (!crew.empty()) item(*crew[0], Loc("#autoLOC_6001969"));
        return out.rows;
    }
    struct Group {
        uint32_t partId;
        const AvailablePart* info;
        std::vector<std::shared_ptr<ProtoCrewMember>> crew;
    };
    std::vector<Group> groups;  // GetVesselCrewByAvailablePart, KnowledgeBase.cs:223
    if (v.loaded) {
        for (Part* p : v.Parts())
            if (!p->protoModuleCrew.empty()) groups.push_back({p->fields.flightID, p->partInfo, p->protoModuleCrew});
    } else if (v.protoVessel != nullptr) {
        for (const auto& p : v.protoVessel->protoPartSnapshots)
            if (!p->protoModuleCrew.empty()) groups.push_back({p->flightID, p->partInfo, p->protoModuleCrew});
    }
    const auto title = [](const AvailablePart* info) { return info != nullptr ? Localizer::Format(info->title) : std::string(); };
    dotnet::ListSort(groups, [&](const Group& a, const Group& b) { return dotnet::CompareCulture(title(a.info), title(b.info)); });
    for (Group& g : groups) {
        dotnet::ListSort(g.crew, [](const std::shared_ptr<ProtoCrewMember>& a, const std::shared_ptr<ProtoCrewMember>& b) {
            return a->seatIdx < b->seatIdx ? -1 : (a->seatIdx > b->seatIdx ? 1 : 0);
        });
        out.Section("<color=#e6752a>" + CutString(title(g.info), 28, "..") + "</color>");
        for (const std::shared_ptr<ProtoCrewMember>& pcm : g.crew) {
            if (!pcm) continue;
            std::string seat = seams.seatName ? seams.seatName(v, g.partId, pcm->seatIdx) : std::string();
            item(*pcm, seat.empty() ? std::string("Passenger seat") : seat);
        }
    }
    return out.rows;
}

// CreateUnownedTrackingInfoList (KbApp_UnownedInfo.cs:52) and UpdateTrackingInfoList (:91). The values come from DiscoveryInfo's KnowledgeItems
// (DiscoveryInfo.cs:111), which answer with a fixed text until the object is known that well.
std::vector<KbRow> UnownedInfoRows(Vessel& v) {
    Rows out;
    const DiscoveryInfo& d = v.GetDiscoveryInfo();
    const auto known = [&](DiscoveryLevels lvl, const std::string& value, const char* fallback) {
        return d.HaveKnowledgeAbout(lvl) ? value : Loc(fallback);
    };
    out.Add(KSPCORE_KB_ROW_NAME, CutString(known(DiscoveryLevels::Name, v.RevealDisplayName(), "#autoLOC_6002224"), 20, ".."));
    out.Section(Loc("#autoLOC_463080"));
    const bool vectors = d.HaveKnowledgeAbout(DiscoveryLevels::StateVectors);
    const std::string type = known(DiscoveryLevels::Appearance, v.RevealType(), "#autoLOC_6002228");
    std::string icon;
    for (const char c : type)
        if (c != ' ') icon += c;
    out.Add(KSPCORE_KB_ROW_BOX, "").icon = Lower(icon);
    const std::string tracking = d.HaveKnowledgeAbout(DiscoveryLevels::Presence)
                                     ? Loc(vectors ? "#autoLOC_6002222" : "#autoLOC_6002221")
                                     : Loc("#autoLOC_6002221");
    const double now = Planetarium::GetUniversalTime();
    out.Pair("", Green(tracking));
    out.Pair(Loc(vectors ? "#autoLOC_463116" : "#autoLOC_5050038"),
             Loc("#autoLOC_463117", KSPUtil::PrintTime(now - d.lastObservedTime(), 2, false)));
    out.Pair(Loc("#autoLOC_900652"), Green(known(DiscoveryLevels::Presence, std::string(1, static_cast<char>('A' + static_cast<int>(d.objectSize()))), "#autoLOC_6002223")));
    KbRow& s = out.Add(KSPCORE_KB_ROW_SIGNAL, Loc("#autoLOC_900650"));
    s.number = static_cast<double>(static_cast<float>(d.GetSignalStrength(now)));
    out.Add(KSPCORE_KB_ROW_TEXT, Green(known(DiscoveryLevels::StateVectors, v.RevealSituationString(), "#autoLOC_6002225")));
    out.Section(Loc("#autoLOC_463099"));
    // DiscoveryInfo.GetSizeClassDescription (the comet's own text needs the CometVessel module, which core does not have)
    static const char* const kSize[] = {"#autoLOC_184772", "#autoLOC_184774",  "#autoLOC_184776",  "#autoLOC_184778",  "#autoLOC_184780",
                                        "#autoLOC_6011130", "#autoLOC_6011131", "#autoLOC_6011132", "#autoLOC_6011133"};
    const int size = static_cast<int>(d.objectSize());
    out.Add(KSPCORE_KB_ROW_TEXT, Loc(size >= 0 && size < 9 ? kSize[size] : "#autoLOC_184782"));
    return out.rows;
}

// ActivateApp, KbApp_PlanetInfo.cs:11
std::vector<KbRow> PlanetInfoRows(CelestialBody& body) {
    Rows out;
    out.Add(KSPCORE_KB_ROW_NAME, Upper(Loc("#autoLOC_7001301", body.displayName())));
    out.Add(KSPCORE_KB_ROW_TEXT, Localizer::Format(body.bodyDescription));
    return out.rows;
}

// ActivateApp, KbApp_PlanetParameters.cs:21
std::vector<KbRow> PlanetParameterRows(CelestialBody& body) {
    Rows out;
    out.Add(KSPCORE_KB_ROW_NAME, Upper(Loc("#autoLOC_7001301", body.displayName())));
    const double r = body.Radius, mu = body.GetGravParameter();
    out.Section(Loc("#autoLOC_462403"));
    out.Pair(Loc("#autoLOC_462417"), " " + Teal(Num(r / 1000.0, "N0") + " " + Loc("#autoLOC_7001405")));
    out.Pair(Loc("#autoLOC_462420"), Teal(Num(12.566370964050293 * r * r, "0.###E+0") + " " + Loc("#autoLOC_7001402")));
    out.Pair(Loc("#autoLOC_462423"), Teal(Num(body.Mass, "0.###E+0") + " " + Loc("#autoLOC_7001403")));
    out.Pair(Loc("#autoLOC_462426"), Teal(Num(mu, "0.###E+0") + " " + Loc("#autoLOC_7001404")));
    out.Pair(Loc("#autoLOC_462429"), Teal(Num(body.GeeASL, "0.#####") + " " + Loc("#autoLOC_7001413")));
    const float escape = Mathf::Sqrt(static_cast<float>(2.0 * mu / r));
    out.Pair(Loc("#autoLOC_462432"), Teal(career::LocalizeNumber(escape, "0.0") + Loc("#autoLOC_7001415")));
    out.Pair(Loc("#autoLOC_462435"), Teal(KSPUtil::PrintTime(body.rotationPeriod, 3, false)));
    out.Pair(Loc("#autoLOC_462438"), Teal(Num(body.GetSphereOfInfluence() / 1000.0, "N0") + " " + Loc("#autoLOC_7001405")));
    out.Section(Loc("#autoLOC_462406"));
    out.Pair(Loc("#autoLOC_462448"), Teal(Loc(body.atmosphere ? "#autoLOC_439855" : "#autoLOC_439856")));
    if (body.atmosphere) {
        out.Pair(Loc("#autoLOC_462453"), Teal(Num(body.atmosphereDepth, "N0") + " " + Loc("#autoLOC_7001411")));
        out.Pair(Loc("#autoLOC_462456"),
                 Teal(Num(body.atmospherePressureSeaLevel * PhysicsGlobals::KpaToAtmospheres(), "0.#####") + " " + Loc("#autoLOC_7001419")));
        out.Pair(Loc("#autoLOC_462459"), Teal(Num(body.atmosphereTemperatureSeaLevel, "0.##") + " " + Loc("#autoLOC_7001406")));
    }
    return out.rows;
}

// CreateResourceList (KbApp_PlanetResources.cs:261): the three lists, the shown one ordered and written out
std::vector<KbRow> PlanetResourceRows(CelestialBody& body, const KbResourceView& view) {
    Rows out;
    out.Add(KSPCORE_KB_ROW_NAME, Upper(Loc("#autoLOC_7001301", body.displayName())));
    ResourceMap* map = ResourceMap::Instance();
    if (map == nullptr) return out.rows;
    static const HarvestTypes kTabs[] = {HarvestTypes::Planetary, HarvestTypes::Oceanic, HarvestTypes::Atmospheric};
    const std::vector<PlanetaryResource> found = map->GetResourceItemList(kTabs[static_cast<int>(view.tab)], body);
    float total = 0.0f;
    for (const PlanetaryResource& r : found) total = static_cast<float>(total + r.fraction);
    struct Item {
        std::string name;
        float fraction;
    };
    std::vector<Item> items;
    for (const PlanetaryResource& r : found) {
        const PartResourceDefinition* def = PartResourceLibrary::Instance()->GetDefinition(r.resourceName);
        items.push_back({def != nullptr ? def->displayName() : r.resourceName, r.fraction});  // ResourceDataItem, :29
    }
    dotnet::ListSort(items, [&](const Item& a, const Item& b) {  // RUIutils.SortAscDescPrimarySecondary
        const int name = dotnet::CompareCulture(a.name, b.name);
        const int fraction = a.fraction < b.fraction ? -1 : (a.fraction > b.fraction ? 1 : 0);
        const int primary = view.sortByResource ? name : fraction, secondary = view.sortByResource ? fraction : name;
        const int result = primary != 0 ? primary : secondary;
        return view.sortAscending ? result : -result;
    });
    for (const Item& i : items) {
        if (!(i.fraction > 0.0f)) continue;
        KbRow& row = out.Add(KSPCORE_KB_ROW_RESOURCE, i.name,
                             career::LocalizeNumber(static_cast<float>(i.fraction * 100.0f), "f1") + "%");
        row.number = static_cast<double>(i.fraction);
        row.share = static_cast<double>(static_cast<float>(i.fraction / total));
    }
    if (!map->IsPlanetScanned(body.flightGlobalsIndex))
        out.Add(KSPCORE_KB_ROW_TEXT, Loc("#autoLOC_462688"));
    else if (items.empty())
        out.Add(KSPCORE_KB_ROW_TEXT, Loc("#autoLOC_462695"));
    return out.rows;
}

}  // namespace ksp::ui
