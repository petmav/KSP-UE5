// wpfix9: CometVessel.cs start-up (see include/ksp/modules/comet_vessel.hpp).
#include "ksp/modules/comet_vessel.hpp"

#include <algorithm>

#include "ksp/career/career_environment.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/planetarium.hpp"
#include "ksp/core/exceptions.hpp"
#include "ksp/core/log.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/vessel/discovery_info.hpp"
#include "ksp/fineprint/space_objects.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/save/proto_vessel.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp {
using GE = events::GameEvents;

// CometVessel.cs:112 (the GameEvents subscriptions are not ported: see the header)
void CometVessel::OnAwake() {
    if (VesselPtr() != nullptr) VesselPtr()->comet = this;
}

namespace {
// CometVessel.cs:207
void SetSituationRanges(VesselRanges::Situation& sit) {
    CometManager* m = CometManager::Instance;
    if (m == nullptr) throw NullReferenceException("CometManager.Instance");
    sit.load = m->vesselRangeOrbitLoadOverride;
    sit.unload = m->vesselRangeOrbitUnloadOverride;
    sit.pack = m->vesselRangeOrbitPackOverride;
    sit.unpack = m->vesselRangeOrbitUnpackOverride;
}
}  // namespace

// CometVessel.cs:126 (part.name is the Part's gameObjectName; StartCoroutine("WaitAndUpdateVFXDimensions") at the end is the VFX side: not ported)
void CometVessel::OnStart() {
    Vessel* v = VesselPtr();
    const std::string typeName = Get<std::string>("typeName");
    uint32_t cometPartId = Get<uint32_t>("cometPartId");
    bool flag = true;
    if (!v->parts.empty()) {
        for (size_t i = 0; i < v->parts.size(); i++) {
            if (v->parts[i]->gameObjectName.find("PotatoComet") != std::string::npos) {
                if (cometPartId == 0 && !typeName.empty()) {
                    cometPartId = v->parts[i]->fields.persistentId;
                    flag = false;
                    break;
                }
                if (cometPartId == v->parts[i]->fields.persistentId) {
                    flag = false;
                    break;
                }
            }
        }
    }
    if (flag && v->protoVessel != nullptr) {
        for (size_t j = 0; j < v->protoVessel->protoPartSnapshots.size(); j++) {
            const ProtoPartSnapshot& snap = *v->protoVessel->protoPartSnapshots[j];
            if (!(snap.partName.has_value() && *snap.partName == "PotatoComet")) continue;
            if (cometPartId == 0) {
                ConfigNode* node = nullptr;
                if (v->protoVessel->vesselModules && v->protoVessel->vesselModules->TryGetNode("CometVessel", node)) {
                    std::string value;
                    if (node->TryGetValue("typeName", value) && !value.empty()) {
                        cometPartId = snap.persistentId;
                        flag = false;
                        break;
                    }
                }
            }
            if (cometPartId == snap.persistentId) {
                flag = false;
                break;
            }
        }
    }
    Set<uint32_t>("cometPartId", cometPartId);
    if (flag) {
        // vessel.vesselModules.Remove(this); vessel.Comet = null; Object.Destroy(this); return
        // (the local reference keeps this object alive until the function has returned)
        std::shared_ptr<VesselModule> self;
        auto& mods = v->vesselModules;
        const auto it = std::find_if(mods.begin(), mods.end(), [this](const std::shared_ptr<VesselModule>& m) { return m.get() == this; });
        if (it != mods.end()) {
            self = *it;
            mods.erase(it);
        }
        v->comet = nullptr;
        destroyed_ = true;
        return;
    }
    cometType_ = CometManager::GetCometOrbitType(typeName);
    if (cometType_ == nullptr) {
        log::Error("[CometVessel]: Unable to find CometType:" + typeName);
        return;
    }
    isCometTypeReady_ = true;
    lastUpdateUT_ = Planetarium::GetUniversalTime();
    // if ((bool)FlightGlobals.fetch) homeBodySMA = FlightGlobals.GetHomeBody().orbit.semiMajorAxis
    if (CelestialBody* home = CareerEnvironment::Current().HomeBody()) {
        if (home->orbit() != nullptr && home->orbit()->GetOrbit() != nullptr) homeBodySMA_ = home->orbit()->GetOrbit()->semiMajorAxis;
    }
    SetSituationRanges(v->vesselRanges.orbit);
    SetSituationRanges(v->vesselRanges.subOrbital);
    SetSituationRanges(v->vesselRanges.escaping);
    SetSituationRanges(v->vesselRanges.flying);
    SetSituationRanges(v->vesselRanges.splashed);
    SetSituationRanges(v->vesselRanges.landed);
    SetSituationRanges(v->vesselRanges.prelaunch);
}

// CometVessel.cs:307
void CometVessel::Update() {
    if (!isCometTypeReady_) return;
    Vessel* v = VesselPtr();
    const double universalTime = Planetarium::GetUniversalTime();
    double num = CometManager::VFXUpdateFrequency();
    Planetarium* planetarium = Planetarium::fetch;
    if (v->mainBody() != nullptr && planetarium != nullptr && v->mainBody() != planetarium->Sun) num = CometManager::VFXUpdateFrequencyInAtmosphere();
    if (universalTime > lastUpdateUT_ + num) {
        lastUpdateUT_ = universalTime;
        UpdateVFXDimensions();
    }
}

// CometVessel.cs:325 (overrideVFXRatio is a debug override of the prefab: false). The near dust and geyser ratios only scale particles.
void CometVessel::UpdateVFXDimensions() {
    Vessel* v = VesselPtr();
    CometManager* m = CometManager::Instance;
    Planetarium* planetarium = Planetarium::fetch;
    if (m == nullptr || planetarium == nullptr || planetarium->Sun == nullptr) return;
    if (homeBodySMA_ < 1.0) {
        if (CelestialBody* home = CareerEnvironment::Current().HomeBody())
            if (home->orbit() != nullptr && home->orbit()->GetOrbit() != nullptr) homeBodySMA_ = home->orbit()->GetOrbit()->semiMajorAxis;
    }
    const double currentDistanceToSun = (v->GetWorldPos3D() - planetarium->Sun->position).magnitude();
    const float distanceRatio = f32store(static_cast<float>(currentDistanceToSun / (Get<double>("vfxStartDistance") * homeBodySMA_)));
    vfxRatio_ = m->vfxSizeFromDistance.Evaluate(distanceRatio);
    float atmosphereVFXRatio = 1.0f;
    CelestialBody* body = v->mainBody();
    if (body != nullptr && body != planetarium->Sun) {
        float num = 1.0f;
        if (body->atmosphere) {
            num = f32store(1.0f - fx(static_cast<float>(body->GetPressure(v->altitude))) / m->atmospherePressureForVFXFade);
            num = Mathf::Clamp01(num);
            num = m->atmospherePressureFadeDistributionForVFXFade.Evaluate(num);
        }
        const float num2 = Mathf::Abs(static_cast<float>(v->graviticAcceleration.magnitude()));
        const float num3 = f32store(fx(num2) * m->gravityMultiplierForVFXFadeEnd - m->gravitySubtractionForVFXFadeEnd);
        const float num4 = f32store(fx(num3) + fx(num2) * m->gravityAdditionForVFXFadeStart);
        float value = f32store((fx(static_cast<float>(v->srfSpeed)) - num3) / (fx(num4) - num3));
        value = Mathf::Clamp01(value);
        atmosphereVFXRatio = f32store(fx(num) * value);
    }
    (void)atmosphereVFXRatio;  // fades the particles only
    const double comaWidth = static_cast<double>(vfxRatio_) * Get<double>("comaWidthRatio") * static_cast<double>(Get<float>("radius"));
    Set<double>("comaWidth", comaWidth);
    Set<double>("tailWidth", Get<double>("tailMaxWidthRatio") * comaWidth);
    Set<double>("ionTailWidth", Get<double>("ionTailMaxWidthRatio") * comaWidth);
    Set<double>("tailLength", Get<double>("tailMaxLengthRatio") * comaWidth);
    vfxRatioSet_ = true;
    GE::onCometVFXDimensionsModified.Fire(this);
}

// CometVessel.cs:294 (the GameObject and map object renames are the scene's)
void CometVessel::OnKnowledgeChange(Vessel& v) {
    Vessel* own = VesselPtr();
    if (own == nullptr || v.persistentId != own->persistentId || Get<bool>("hasName") ||
        !v.GetDiscoveryInfo().HaveKnowledgeAbout(DiscoveryLevels::StateVectors))
        return;
    const std::string to = DiscoverableObjectsUtil::GenerateCometName();
    const std::string from = v.vesselName;
    v.vesselName = to;
    // sic: the C# assigns vesselName inside `to`'s initialiser and passes (vesselName, to), the same text twice
    GE::onVesselRename.Fire(GE::HostedFromToAction<Vessel*, std::string>(own, to, to));
    Set<bool>("hasName", true);
}

namespace detail {
void RegisterCometVessel() {
    VesselModuleFactory::Register("CometVessel", [](const ModuleClassInfo& c) {
        return std::static_pointer_cast<VesselModule>(std::make_shared<CometVessel>(c));
    });
}
}  // namespace detail

}  // namespace ksp
