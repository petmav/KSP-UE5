// WP-34a: the instruments and switches of the interiors. Each class is the C# class of the same name; what it sets on a transform,
// renderer, light or text object is recorded as an `Output` (ksp/interior/internal_model.hpp).
#include "ksp/interior/internal_modules.hpp"

#include <cmath>

#include "ksp/career/format.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/core/log.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/input/flight_input_handler.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/math/mathfx.hpp"
#include "ksp/orbit/maneuver_node.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/orbit_driver.hpp"
#include "ksp/orbit/patched_conic_solver.hpp"
#include "ksp/parts/cs_parse.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/staging/stage_manager.hpp"
#include "ksp/unity/mathf.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/vessel/action_group_list.hpp"
#include "ksp/vessel/vessel.hpp"

namespace KSPLoc = ksp::KSP::Localization;

namespace ksp::interior {

namespace {

bool Has(const ConfigNode& n, const char* k) { return n.GetValuePtr(k) != nullptr; }
void Str(const ConfigNode& n, const char* k, std::string& v) {
    if (const std::string* s = n.GetValuePtr(k)) v = *s;
}
void Flt(const ConfigNode& n, const char* k, float& v) {
    if (const std::string* s = n.GetValuePtr(k)) cs::FloatTryParse(*s, v);
}
void Bool(const ConfigNode& n, const char* k, bool& v) {
    if (const std::string* s = n.GetValuePtr(k)) cs::BoolTryParse(*s, v);
}
void Vec(const ConfigNode& n, const char* k, Vector3f& v) {
    if (Has(n, k)) v = ConfigNode::ParseVector3(*n.GetValuePtr(k));
}
void Col(const ConfigNode& n, const char* k, Color& v) {
    if (Has(n, k)) v = ConfigNode::ParseColor(*n.GetValuePtr(k));
}

void SetColor(Output& o, const Color& c) {
    o.v[0] = c.r;
    o.v[1] = c.g;
    o.v[2] = c.b;
    o.v[3] = c.a;
}
void SetQuat(Output& o, const Quaternionf& q) {
    o.v[0] = q.x;
    o.v[1] = q.y;
    o.v[2] = q.z;
    o.v[3] = q.w;
}
void SetVec(Output& o, const Vector3f& p) {
    o.v[0] = p.x;
    o.v[1] = p.y;
    o.v[2] = p.z;
}

// Time.deltaTime
float Dt() { return Time::deltaTime; }
float Mul(float a, float b) { return f32store(fx(a) * fx(b)); }

// a dial hand: localRotation = initial * AngleAxis(angle, axis)
void Hand(InternalModule& m, const std::string& target, const std::string& base, float angle, const Vector3f& axis) {
    Output& o = m.Out(OutputKind::RotateFromInitial, target);
    o.base = base;
    o.value = angle;
    SetQuat(o, UnityNative::AngleAxis(angle, axis));
}

// ---- dials --------------------------------------------------------------------------------------------------------------------

// InternalAltimeterThreeHands.cs
class AltimeterThreeHands : public InternalModule {
    std::string hand100Name = "hand100", hand1000Name = "hand1000", hand10000Name = "hand10000";
    Vector3f handAxis{0.0f, 0.0f, 1.0f};
    float smoothing = 10.0f;
    float altitude = 0.0f;
    bool found = false;

    void LoadFields(const ConfigNode& n) override {
        Str(n, "hand100Name", hand100Name);
        Str(n, "hand1000Name", hand1000Name);
        Str(n, "hand10000Name", hand10000Name);
        Vec(n, "handAxis", handAxis);
        Flt(n, "smoothing", smoothing);
    }
    void OnAwake() override {  // :39
        found = prop->FindModelTransform(hand100Name) != nullptr && prop->FindModelTransform(hand1000Name) != nullptr &&
                prop->FindModelTransform(hand10000Name) != nullptr;
    }
    void OnUpdate() override {  // :52
        if (!found) return;
        altitude = Mathf::Lerp(altitude, static_cast<float>(vessel()->altitude), Mul(smoothing, Dt()));
        float hundreds = 0.0f, thousands = 0.0f, tenThousands = 0.0f;
        if (altitude != 0.0f) {
            hundreds = f32store(fx(altitude) / 1000.0f);
            thousands = f32store(fx(altitude) / 10000.0f);
            tenThousands = f32store(fx(altitude) / 100000.0f);
        }
        Hand(*this, hand100Name, hand100Name, Mul(hundreds, 360.0f), handAxis);
        Hand(*this, hand1000Name, hand100Name, Mul(thousands, 360.0f), handAxis);  // :45 hand1000Initial = hand100's rotation
        Hand(*this, hand10000Name, hand10000Name, Mul(tenThousands, 360.0f), handAxis);
    }
};

// InternalCompass.cs
class Compass : public InternalModule {
    std::string indicatorName = "indicator";
    Vector3f axis{0.0f, 0.0f, 1.0f};
    float smooth = 10.0f, current = 0.0f;
    bool found = false;
    void LoadFields(const ConfigNode& n) override {
        Str(n, "indicatorName", indicatorName);
        Vec(n, "axis", axis);
        Flt(n, "smooth", smooth);
    }
    void OnAwake() override { found = prop->FindModelTransform(indicatorName) != nullptr; }
    void OnUpdate() override {
        if (!found) return;
        current = Mathf::LerpAngle(current, FlightGlobals::ship_heading, Mul(smooth, Dt()));
        Hand(*this, indicatorName, indicatorName, current, axis);
    }
};

// InternalVSI.cs / InternalRadarAltitude.cs
class IncrementDial : public InternalModule {
public:
    explicit IncrementDial(bool radar) : radar_(radar) {}

private:
    bool radar_;
    std::string indicatorName = "indicator";
    DialIncrement increments;
    Vector3f axis{0.0f, 0.0f, 1.0f};
    float smooth = 10.0f, smoothed = 0.0f;
    bool found = false;
    void LoadFields(const ConfigNode& n) override {
        Str(n, "indicatorName", indicatorName);
        Vec(n, "axis", axis);
        Flt(n, "smooth", smooth);
        if (const ConfigNode* inc = n.GetNode("increments")) increments.Load(*inc);
    }
    void OnAwake() override { found = prop->FindModelTransform(indicatorName) != nullptr; }
    void OnUpdate() override {
        if (!found) return;
        float value;
        if (radar_) {  // InternalRadarAltitude.cs:36
            value = static_cast<float>(vessel()->radarAltitude);
            if (value < 0.0f && vessel()->heightFromTerrain > 0.0f) value = vessel()->heightFromTerrain;
        } else {
            value = static_cast<float>(FlightGlobals::ship_verticalSpeed());
        }
        smoothed = Mathf::Lerp(smoothed, value, Mul(smooth, Dt()));
        if (increments.increments.empty()) return;  // increments[-1] throws in the C#
        Hand(*this, indicatorName, indicatorName, increments.CalculateAngle(smoothed), axis);
    }
};

// InternalAtmosphereDepth.cs
class AtmosphereDepth : public InternalModule {
    std::string indicatorName = "indicator";
    Vector3f min{0.0f, 0.0f, 0.0f}, max{10.0f, 0.0f, 0.0f};
    float minValue = 1.0f, maxValue = 100000.0f, log = 2.71828f, smooth = 10.0f;
    float logMin = 0.0f, logMax = 0.0f, atmosphereDepth = 0.0f;
    Node* hand = nullptr;
    Vector3f tgtPos;
    const CelestialBody* body = nullptr;
    double densityRecip = 1.0;
    void LoadFields(const ConfigNode& n) override {
        Str(n, "indicatorName", indicatorName);
        Vec(n, "min", min);
        Vec(n, "max", max);
        Flt(n, "minValue", minValue);
        Flt(n, "maxValue", maxValue);
        Flt(n, "log", log);
        Flt(n, "smooth", smooth);
    }
    void OnAwake() override {  // :46
        if (hand == nullptr) hand = prop->FindModelTransform(indicatorName);
        logMin = Mathf::Log(minValue, log);
        logMax = Mathf::Log(maxValue, log);
    }
    void OnUpdate() override {  // :56
        if (hand == nullptr) return;
        const CelestialBody* current = FlightGlobals::currentMainBody;
        if (current == nullptr) return;
        if (body != current) {
            body = current;
            densityRecip = body->atmosphere ? 1.0 / body->GetDensity(body->GetPressure(0.0), body->GetTemperature(0.0)) : 1.0;
        }
        float tgtValue = 0.0f;
        if (body->atmosphere) {
            const Vessel* active = FlightGlobals::ActiveVessel;
            if (active == nullptr) return;
            atmosphereDepth = static_cast<float>(active->atmDensity * densityRecip);
            if (atmosphereDepth > 1.0f) atmosphereDepth = 1.0f;
            tgtValue = Mathf::Pow(atmosphereDepth, 0.25f);
            tgtPos = Vector3f::Lerp(min, max, tgtValue);
        } else {
            tgtPos = min;
        }
        hand->position = Vector3f::Lerp(hand->position, tgtPos, Mul(Dt(), smooth));
        Output& o = Out(OutputKind::LocalPosition, indicatorName);
        o.value = tgtValue;
        SetVec(o, hand->position);
    }
};

// InternalAxisIndicatorPitch / Roll / Yaw.cs
class AxisIndicator : public InternalModule {
public:
    explicit AxisIndicator(int axis) : axis_(axis) {}

private:
    int axis_;  // 0 pitch, 1 roll, 2 yaw
    std::string indicatorName = "indicator";
    Vector3f min{-10.0f, 0.0f, 0.0f}, max{10.0f, 0.0f, 0.0f}, mid;
    float smooth = 10.0f, current = 0.0f;
    Node* hand = nullptr;
    void LoadFields(const ConfigNode& n) override {
        Str(n, "indicatorName", indicatorName);
        Vec(n, "min", min);
        Vec(n, "max", max);
        Flt(n, "smooth", smooth);
    }
    void OnAwake() override {
        if (hand == nullptr) hand = prop->FindModelTransform(indicatorName);
        mid = (max + min) / 2.0f;
    }
    void OnUpdate() override {
        if (hand == nullptr) return;
        const FlightCtrlState& s = FlightInputHandler::state;
        const float input = axis_ == 0 ? s.pitch : axis_ == 1 ? s.roll : s.yaw;
        current = Mathf::Lerp(current, input, Mul(smooth, Dt()));
        const Vector3f p = current < 0.0f ? Vector3f::Lerp(mid, min, 0.0f - current) : Vector3f::Lerp(mid, max, current);
        Output& o = Out(OutputKind::LocalPosition, indicatorName);
        o.value = current;
        SetVec(o, p);
    }
};

// InternalAnimationAltimeter.cs / InternalAnimationAirSpeed.cs
class AnimationGauge : public InternalModule {
public:
    explicit AnimationGauge(bool airspeed) : airspeed_(airspeed), end(airspeed ? 100000.0f : 100000.0f) {}

private:
    bool airspeed_;
    std::string animationName = "anim";
    float start = 0.0f, end;
    bool atmospheric = false;
    std::vector<Node*> animations;
    void LoadFields(const ConfigNode& n) override {
        Str(n, "animationName", animationName);
        Flt(n, airspeed_ ? "airSpeedStart" : "altitudeStart", start);
        Flt(n, airspeed_ ? "airSpeedEnd" : "altitudeEnd", end);
        Bool(n, "atmospheric", atmospheric);
    }
    void OnAwake() override {
        if (animations.empty()) animations = prop->FindModelAnimators(animationName);
    }
    void OnUpdate() override {
        if (animations.empty()) return;
        float t;
        if (!airspeed_)
            t = Mathf::Lerp(start, end, static_cast<float>(vessel()->altitude));
        else if (atmospheric && vessel()->staticPressurekPa <= 0.0)
            t = 0.0f;
        else
            t = Mathf::Lerp(start, end, static_cast<float>(vessel()->srf_velocity.magnitude()));
        for (const Node* n : animations) {
            Output& o = Out(OutputKind::Animation, n->name);
            o.text = animationName;
            o.value = t;
        }
    }
};

// ---- nav ball -------------------------------------------------------------------------------------------------------------------

// InternalNavBall.cs
class NavBall : public InternalModule {
    struct Marker {
        const char* field;
        std::string name;
        Node* node = nullptr;
    };
    enum { Prograde, Retrograde, ProgradeWaypoint, RetrogradeWaypoint, RetrogradeDeltaV, ProgradeDeltaV, Normal, AntiNormal, RadialIn,
           RadialOut, NavWaypointMarker, Maneuver, kMarkers };
    std::string navBallName = "navBall";
    Vector3f iconUp{0.0f, 0.0f, 1.0f}, vesselOffset{90.0f, 0.0f, 0.0f}, gaugeOffset{90.0f, 0.0f, 0.0f};
    float vectorVelocityThreshold = 0.1f;
    std::array<Marker, kMarkers> markers{{{"progradeVectorName", "progradeVector"},
                                          {"retrogradeVectorName", "retrogradeVector"},
                                          {"progradeWaypointName", "progradeWaypoint"},
                                          {"retrogradeWaypointName", "retrogradeWaypoint"},
                                          {"retrogradeDeltaVName", "retrogradeDeltaV"},
                                          {"progradeDeltaVName", "progradeDeltaV"},
                                          {"normalVectorName", "NormalVector"},
                                          {"antiNormalVectorName", "antiNormalVector"},
                                          {"radialInVectorName", "RadialInVector"},
                                          {"radialOutVectorName", "RadialOutVector"},
                                          {"navWaypointVectorName", "NavWaypointVector"},
                                          {"maneuverArrowName", "ManeuverArrow"}}};
    Node* navBall = nullptr;
    Quaternionf vesselOffsetRotation, gaugeOffsetRotation;

    void LoadFields(const ConfigNode& n) override {
        Str(n, "navBallName", navBallName);
        for (Marker& m : markers) Str(n, m.field, m.name);
        Vec(n, "iconUp", iconUp);
        Vec(n, "vesselOffset", vesselOffset);
        Vec(n, "gaugeOffset", gaugeOffset);
        Flt(n, "vectorVelocityThreshold", vectorVelocityThreshold);
    }
    void SetActive(const Marker& m, bool on) {
        if (m.node != nullptr) Out(OutputKind::Active, m.name).active = on;
    }
    void OnAwake() override {  // :112
        if (navBall == nullptr) navBall = prop->FindModelTransform(navBallName);
        for (size_t i = 0; i < markers.size(); ++i) {
            Marker& m = markers[i];
            if (m.node != nullptr || m.name.empty()) continue;
            m.node = prop->FindModelTransform(m.name);
            if (i == NavWaypointMarker || i == Maneuver) SetActive(m, false);
        }
        vesselOffsetRotation = UnityNative::Euler(vesselOffset);
        gaugeOffsetRotation = UnityNative::Euler(gaugeOffset);
    }
    // `marker.localRotation = vesselOffset * ship_orientation_offset * FromToRotation(iconUp, v) * gaugeOffset;
    //  marker.rotation = AngleAxis(-90, marker.forward) * LookRotation(marker.forward, -prop.forward)` (:222)
    void Point(const Marker& m, const Vector3f& v) {
        if (m.node == nullptr) return;
        const Quaternionf local = vesselOffsetRotation * FlightGlobals::ship_orientation_offset * UnityNative::FromToRotation(iconUp, v) *
                                  gaugeOffsetRotation;
        const Quaternionf parent = m.node->parent != nullptr ? m.node->parent->RotationToRoot() : Quaternionf::identity();
        const Vector3f z(0.0f, 0.0f, 1.0f);
        const Vector3f forward = (parent * local) * z;
        const Vector3f up = -(prop->node->RotationToRoot() * z);
        const Quaternionf world = UnityNative::AngleAxis(-90.0f, forward) * UnityNative::LookRotation(forward, up);
        SetQuat(Out(OutputKind::LocalRotation, m.name), UnityNative::Inverse(parent) * world);
    }
    void OnUpdate() override {  // :197
        const Vessel* active = FlightGlobals::ActiveVessel;
        if (navBall == nullptr || active == nullptr || active->orbitDriver == nullptr) return;
        SetQuat(Out(OutputKind::LocalRotation, navBallName),
                vesselOffsetRotation * FlightGlobals::ship_orientation * gaugeOffsetRotation);
        Vector3f vector;
        switch (FlightGlobals::speedDisplayMode()) {
            case FlightGlobals::SpeedDisplayModes::Surface: vector = FlightGlobals::ship_srfVelocity().ToVector3f(); break;
            case FlightGlobals::SpeedDisplayModes::Target: vector = FlightGlobals::ship_tgtVelocity.ToVector3f(); break;
            default: vector = FlightGlobals::ship_obtVelocity().ToVector3f(); break;
        }
        const Vector3f wCoM = active->CurrentCoM();
        const Vector3f obtVel = active->orbitDriver->orbit->GetVel(active->mainBody()).ToVector3f();
        const Vector3f cbPos = active->mainBody()->position.ToVector3f();
        const Vector3f radial = Vector3f::ProjectOnPlane((wCoM - cbPos).normalized(), obtVel).normalized();
        const Vector3f normal = Vector3f::Cross(radial, obtVel.normalized());
        bool flag = vector.magnitude() >= vectorVelocityThreshold;
        const auto vec = [&](int i, const Vector3f& v, bool on) {
            Point(markers[static_cast<size_t>(i)], v);
            SetActive(markers[static_cast<size_t>(i)], on);
        };
        vec(Prograde, vector, flag);
        vec(Retrograde, -vector, flag);
        flag = flag && FlightGlobals::speedDisplayMode() == FlightGlobals::SpeedDisplayModes::Orbit;
        vec(Normal, -normal, flag);
        vec(AntiNormal, normal, flag);
        vec(RadialIn, -radial, flag);
        vec(RadialOut, radial, flag);
        // :257 NavWaypoint.fetch (FinePrint's navigation waypoint) is not ported: the marker stays hidden
        const PatchedConicSolver* solver = active->patchedConicSolver;
        if (solver != nullptr && !solver->maneuverNodes.empty()) {
            Vector3f direction = solver->maneuverNodes[0]->GetBurnVector(active->orbitDriver->orbit.get()).ToVector3f();
            direction = direction.normalized();  // Vector3.Normalize
            if (markers[ProgradeDeltaV].node != nullptr) {
                vec(ProgradeDeltaV, direction, true);
                SetActive(markers[ProgradeWaypoint], false);
            }
            if (markers[RetrogradeDeltaV].node != nullptr) {
                vec(RetrogradeDeltaV, -direction, true);
                SetActive(markers[RetrogradeWaypoint], false);
            }
        } else {
            if (markers[ProgradeDeltaV].node != nullptr) {
                SetActive(markers[ProgradeDeltaV], false);
                SetActive(markers[ProgradeWaypoint], true);
            }
            if (markers[RetrogradeDeltaV].node != nullptr) {
                SetActive(markers[RetrogradeDeltaV], false);
                SetActive(markers[RetrogradeWaypoint], true);
            }
            SetActive(markers[Maneuver], false);
        }
        if (FlightGlobals::vesselTargetMode == VesselTargetModes::None) {
            SetActive(markers[ProgradeWaypoint], false);
            SetActive(markers[RetrogradeWaypoint], false);
        }
        Point(markers[ProgradeWaypoint], FlightGlobals::vesselTargetDirection);
        Point(markers[RetrogradeWaypoint], -FlightGlobals::vesselTargetDirection);
    }
};

// ---- panels, buttons, text ----------------------------------------------------------------------------------------------------

// InternalIndicatorPanel.cs
class IndicatorPanel : public InternalModule {
    enum class Value { SAS, RCS, Gear, KillRot, Stage, Warn, Fuel, Oxygen, MECO, Airlock, Heat, HighG };
    struct Indicator {
        std::string name = "xxx";
        bool enabled = true;
        Color colorOff{0.0f, 0.0f, 0.0f, 1.0f}, colorOn{0.0f, 1.0f, 0.0f, 1.0f};
        Value value = Value::SAS;
        Node* renderer = nullptr;
    };
    std::vector<Indicator> list;
    void LoadFields(const ConfigNode& n) override {  // :101
        const ConfigNode* indicators = n.GetNode("indicators");
        if (indicators == nullptr) return;
        static const char* const names[] = {"SAS", "RCS", "Gear", "KillRot", "Stage", "Warn", "Fuel", "Oxygen", "MECO", "Airlock", "Heat", "HighG"};
        for (const ConfigNode* c : indicators->GetNodes("indicator")) {
            if (!Has(*c, "name")) continue;
            Indicator i;
            Str(*c, "name", i.name);
            Bool(*c, "enabled", i.enabled);
            Col(*c, "colorOff", i.colorOff);
            Col(*c, "colorOn", i.colorOn);
            if (const std::string* v = c->GetValuePtr("value"))
                for (size_t k = 0; k < 12; ++k)
                    if (*v == names[k]) i.value = static_cast<Value>(k);
            list.push_back(std::move(i));
        }
    }
    void Set(const Indicator& i, bool on) {
        if (i.renderer == nullptr) return;
        Output& o = Out(OutputKind::Emissive, i.name);
        o.active = on;
        SetColor(o, on ? i.colorOn : i.colorOff);
    }
    void OnAwake() override {  // :126
        for (Indicator& i : list) {
            i.renderer = prop->FindModelComponent(i.name, kRenderer);
            Set(i, false);
        }
    }
    void OnUpdate() override {  // :137
        const Vessel* v = vessel();
        for (const Indicator& i : list) {
            if (i.renderer == nullptr) continue;
            switch (i.value) {
                case Value::HighG: Set(i, FlightGlobals::ship_geeForce() > 9.0); break;
                case Value::RCS: Set(i, const_cast<Vessel*>(v)->ActionGroups()[KSPActionGroup::RCS]); break;
                case Value::Gear: Set(i, const_cast<Vessel*>(v)->ActionGroups()[KSPActionGroup::Gear]); break;
                case Value::SAS:
                case Value::KillRot: Set(i, const_cast<Vessel*>(v)->ActionGroups()[KSPActionGroup::SAS]); break;
                // the flight scene always has a StageManager; without one (a host that has none) the lamp stays off
                case Value::Stage: Set(i, StageManager::Instance != nullptr && StageManager::CanSeparate()); break;
                default: break;
            }
        }
    }
};

// InternalButtonLight.cs
class ButtonLight : public InternalModule {
    std::string buttonName = "button", lightName = "light";
    bool defaultValue = false, useButtonColor = false, lightsOn = false;
    Color lightColor{1.0f, 1.0f, 1.0f, 1.0f}, buttonColorOn{0.0f, 1.0f, 0.0f, 1.0f}, buttonColorOff{0.0f, 0.0f, 0.0f, 1.0f};
    float lightIntensityOn = 1.0f, lightIntensityOff = 0.0f;
    Node* buttonObject = nullptr;
    std::vector<Node*> lights;
    bool lightsFound = false;
    void LoadFields(const ConfigNode& n) override {
        Str(n, "buttonName", buttonName);
        Str(n, "lightName", lightName);
        Bool(n, "defaultValue", defaultValue);
        Bool(n, "useButtonColor", useButtonColor);
        Col(n, "lightColor", lightColor);
        Col(n, "buttonColorOn", buttonColorOn);
        Col(n, "buttonColorOff", buttonColorOff);
        Flt(n, "lightIntensityOn", lightIntensityOn);
        Flt(n, "lightIntensityOff", lightIntensityOff);
    }
    // value < 0: the light keeps the intensity of the model
    void Light(const Node& n, bool enabled, float intensity) {
        Output& o = Out(OutputKind::Light, n.name);
        o.active = enabled;
        o.value = intensity;
        SetColor(o, lightColor);
    }
    void OnAwake() override {  // :39
        lightsOn = defaultValue;
        if (buttonObject == nullptr) buttonObject = prop->FindModelTransform(buttonName);
        if (!lightsFound) {
            lightsFound = true;
            // Without the .mu the model's lights are unknown; a stand-in of the configured name takes their place (the other
            // stand-ins of this prop are not lights)
            const bool data = prop->hasModel ? prop->hasModelData : model().hasModelData;
            lights = data ? prop->FindModelComponents(kLight) : std::vector<Node*>{prop->FindModelComponent(lightName, kLight)};
            for (const Node* n : lights) Light(*n, lightsOn, -1.0f);
        }
        if (buttonObject != nullptr) {
            InternalButton& b = model().Button(*buttonObject, this);
            b.onTap = [this] { SetLight(!lightsOn); };  // :61
        }
    }
    void SetLight(bool on) {  // :66
        lightsOn = on;
        for (const Node* n : lights) {
            if (lightsOn)
                Light(*n, true, lightIntensityOn);
            else if (lightIntensityOff <= 0.0f)
                Out(OutputKind::Light, n->name).active = false;
            else
                Light(*n, true, lightIntensityOff);
        }
        // GetComponent<Renderer>() of the module's own object (a null renderer throws in the C#)
        Node& own = *prop->node;
        if (useButtonColor && ((own.components & kRenderer) != 0 || !prop->hasModelData)) {
            Output& o = Out(OutputKind::Emissive, own.name);
            o.active = lightsOn;
            SetColor(o, lightsOn ? buttonColorOn : buttonColorOff);
        }
    }
};

// InternalLeverThrottle.cs
class LeverThrottle : public InternalModule {
    std::string leverName = "throttleLever";
    float angleMin = -1.0f, angleMax = -90.0f, speed = 1.5f;
    Vector3f axis{1.0f, 0.0f, 0.0f};
    Node* lever = nullptr;
    void LoadFields(const ConfigNode& n) override {
        Str(n, "leverName", leverName);
        Flt(n, "angleMin", angleMin);
        Flt(n, "angleMax", angleMax);
        Vec(n, "axis", axis);
        Flt(n, "speed", speed);
    }
    void OnAwake() override {  // :28
        if (lever == nullptr) lever = prop->FindModelTransform(leverName);
        if (lever == nullptr) return;
        InternalButton& b = model().Button(*lever, this);
        b.onDrag = [this](float x, float y) {  // :37
            FlightCtrlState& s = FlightInputHandler::state;
            s.mainThrottle = f32store(fx(s.mainThrottle) + (fx(x) + fx(y)) * fx(speed) * fx(Dt()));
            s.mainThrottle = Mathf::Clamp01(s.mainThrottle);
        };
    }
    void OnUpdate() override {  // :43
        if (lever == nullptr) return;
        Hand(*this, leverName, leverName, Mathf::Lerp(angleMin, angleMax, FlightInputHandler::state.mainThrottle), axis);
    }
};

// the KSPFields of InternalSpeed.cs and InternalLabel.cs that describe the TextMeshPro
struct TextStyle {
    float textSize;
    std::string textFont = "Arial", textAlign;
    bool textWrapping = false;
    Color textColor{0.8627f, 0.8627f, 0.8627f, 1.0f};
    void Load(const ConfigNode& n) {
        Flt(n, "textSize", textSize);
        Str(n, "textFont", textFont);
        Str(n, "textAlign", textAlign);
        Bool(n, "textWrapping", textWrapping);
        Col(n, "textColor", textColor);
    }
    Output& Create(InternalModule& m, const std::string& target, const std::string& text) const {
        Output& o = m.Out(OutputKind::Text, target);
        o.value = textSize;
        o.font = textFont;
        o.align = textAlign;
        o.wrapping = textWrapping;
        o.text = text;
        SetColor(o, textColor);
        return o;
    }
};

// InternalSpeed.cs
class Speed : public InternalModule {
    std::string buttonName = "toggleButton", textTransform = "textLabel";
    bool useToggleButton = true, surfaceMode = true;
    TextStyle style{0.1333333f, "Arial", "Left"};
    Node* buttonObject = nullptr;
    Node* text = nullptr;
    void LoadFields(const ConfigNode& n) override {
        Str(n, "buttonName", buttonName);
        Str(n, "textTransform", textTransform);
        Bool(n, "useToggleButton", useToggleButton);
        Bool(n, "surfaceMode", surfaceMode);
        style.Load(n);
    }
    void OnAwake() override {  // :62
        if (useToggleButton && buttonObject == nullptr) {
            buttonObject = prop->FindModelTransform(buttonName);
            useToggleButton = buttonObject != nullptr;
            if (useToggleButton) model().Button(*buttonObject, this).onDown = [] { FlightGlobals::CycleSpeedModes(); };
        }
        if (text == nullptr) {
            text = prop->FindModelTransform(textTransform);
            if (text == nullptr) {
                log::Info("InternalSpeed: Cannot find textTransform '" + textTransform + "'");
                return;
            }
        }
        style.Create(*this, textTransform, std::string());
    }
    void OnUpdate() override {  // :104
        if (text == nullptr) return;
        std::string arg = KSPLoc::Localizer::Format("#autoLOC_7003234");
        double num = 0.0;
        switch (FlightGlobals::speedDisplayMode()) {
            case FlightGlobals::SpeedDisplayModes::Orbit:
                arg = KSPLoc::Localizer::Format("#autoLOC_7003235");
                num = FlightGlobals::ship_obtSpeed();
                break;
            case FlightGlobals::SpeedDisplayModes::Surface:
                arg = KSPLoc::Localizer::Format("#autoLOC_7003236");
                num = FlightGlobals::ship_srfSpeed();
                break;
            case FlightGlobals::SpeedDisplayModes::Target:
                arg = KSPLoc::Localizer::Format("#autoLOC_7003237");
                num = FlightGlobals::ship_tgtSpeed;
                break;
        }
        std::string unit = KSPLoc::Localizer::Format("#autoLOC_180095");
        if (num >= 10000000.0) {
            unit = KSPLoc::Localizer::Format("#autoLOC_180098");
            num /= 1000000.0;
        }
        if (num >= 10000.0) {
            unit = KSPLoc::Localizer::Format("#autoLOC_180103");
            num /= 1000.0;
        }
        const char* format = num >= 1000.0 ? "N0" : num >= 100.0 ? "F1" : "F2";
        Out(OutputKind::Text, textTransform).text = arg + ": " + career::LocalizeNumber(num, format) + " " + unit;
    }
};

// InternalLabel.cs
class Label : public InternalModule {
    std::string transformName = "anim", text = "Label";
    TextStyle style{1.0f, "Arial", "TopLeft"};
    void LoadFields(const ConfigNode& n) override {
        Str(n, "transformName", transformName);
        Str(n, "text", text);
        style.Load(n);
    }
    void OnAwake() override {
        if (prop->FindModelTransform(transformName) == nullptr) {
            log::Info("InternalSeat: Cannot find InternalLabel transformName '" + transformName + "'");
            return;
        }
        style.Create(*this, transformName, text);
    }
};

// InternalFlagDecal.cs
class FlagDecal : public InternalModule {
    std::string textureQuadName;
    void LoadFields(const ConfigNode& n) override { Str(n, "textureQuadName", textureQuadName); }
    void OnUpdate() override {  // the coroutine of OnAwake waits for the part and then does this once
        if (textureQuadName.empty() || !outputs.empty() || part().fields.flagURL.value_or("").empty()) return;
        if (prop->FindModelComponent(textureQuadName, kRenderer) == nullptr) return;
        Out(OutputKind::Texture, textureQuadName).text = *part().fields.flagURL;
    }
};

// InternalCameraSwitch.cs
class CameraSwitch : public InternalModule {
    std::string colliderTransformName = "colliderName", cameraTransformName = "cameraName";
    Node* colliderTransform = nullptr;
    Node* cameraTransform = nullptr;
    void LoadFields(const ConfigNode& n) override {
        Str(n, "colliderTransformName", colliderTransformName);
        Str(n, "cameraTransformName", cameraTransformName);
    }
    void OnAwake() override {  // :18
        if (cameraTransform == nullptr) {
            cameraTransform = prop->FindModelTransform(cameraTransformName);
            if (cameraTransform == nullptr) log::Error("InternalCameraSwitch: cameraTransform '" + cameraTransformName + "' is null");
        }
        if (colliderTransform == nullptr) {
            colliderTransform = prop->FindModelTransform(colliderTransformName);
            if (colliderTransform == nullptr) log::Error("InternalCameraSwitch: colliderTransform '" + colliderTransformName + "' is null");
        }
        if (colliderTransform != nullptr && cameraTransform != nullptr) {
            model().Button(*colliderTransform, this).onDoubleTap = [this] {
                if (ModuleHooks::cameraSwitch) ModuleHooks::cameraSwitch(model(), *cameraTransform);
            };
        }
    }
};

// internalGeneric.cs (empty Start and Update)
class Generic : public InternalModule {};

}  // namespace

void DialIncrement::Load(const ConfigNode& node) {
    increments.clear();
    for (const std::string& v : node.GetValues("inc")) increments.push_back(ConfigNode::ParseVector2(v));
}

float DialIncrement::CalculateAngle(float value) const {
    const bool negative = value < 0.0f;
    float angle = 0.0f;
    if (negative) value = 0.0f - value;
    const int count = static_cast<int>(increments.size());
    int i = count;
    while (i-- > 0) {
        if (!(value <= increments[static_cast<size_t>(i)].y)) {
            const Vector2f a = increments[static_cast<size_t>(i)];
            if (i >= count - 1) {
                angle = a.x;
            } else {
                const Vector2f b = increments[static_cast<size_t>(i) + 1];
                angle = Mathf::Lerp(a.x, b.x, f32store((fx(value) - fx(a.y)) / f32store(fx(b.y) - fx(a.y))));
            }
            break;
        }
    }
    return negative ? 0.0f - angle : angle;
}

std::unique_ptr<InternalModule> MakeModule(const std::string& name) {
    if (name == "InternalSeat") return std::make_unique<InternalSeat>();
    if (name == "InternalCameraSwitch") return std::make_unique<CameraSwitch>();
    if (name == "InternalNavBall") return std::make_unique<NavBall>();
    if (name == "internalGeneric") return std::make_unique<Generic>();
    if (name == "InternalButtonLight") return std::make_unique<ButtonLight>();
    if (name == "InternalAltimeterThreeHands") return std::make_unique<AltimeterThreeHands>();
    if (name == "InternalAtmosphereDepth") return std::make_unique<AtmosphereDepth>();
    if (name == "InternalAxisIndicatorPitch") return std::make_unique<AxisIndicator>(0);
    if (name == "InternalAxisIndicatorRoll") return std::make_unique<AxisIndicator>(1);
    if (name == "InternalAxisIndicatorYaw") return std::make_unique<AxisIndicator>(2);
    if (name == "InternalCompass") return std::make_unique<Compass>();
    if (name == "InternalIndicatorPanel") return std::make_unique<IndicatorPanel>();
    if (name == "InternalSpeed") return std::make_unique<Speed>();
    if (name == "InternalRadarAltitude") return std::make_unique<IncrementDial>(true);
    if (name == "InternalVSI") return std::make_unique<IncrementDial>(false);
    if (name == "InternalLeverThrottle") return std::make_unique<LeverThrottle>();
    if (name == "InternalAnimationAltimeter") return std::make_unique<AnimationGauge>(false);
    if (name == "InternalAnimationAirSpeed") return std::make_unique<AnimationGauge>(true);
    if (name == "InternalLabel") return std::make_unique<Label>();
    if (name == "InternalFlagDecal") return std::make_unique<FlagDecal>();
    return nullptr;
}

}  // namespace ksp::interior
