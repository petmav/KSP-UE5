// WP-UE-03: the camera controllers (FlightCamera, CameraMouseLook, CameraManager, PlanetariumCamera; include/ksp/cameras/) against the
// independent Python reference tools/wpue03/camera_reference.py -> tests/data/wpue03_reference.json.
//
// The reference holds seeded scripted sessions: per frame the real frame delta, the keys / mouse buttons / axes the input device reports,
// the mouse double clicks, commands (setMode, SetDistance, SetFoV, part / no target, vessel switch, target destroyed, map toggle ...) and
// a scripted world (two vessels' transforms, centre of mass, orbit values, angular velocity, a terrain sphere, the navball velocity, a
// target vessel position; for the map: three MapObjects in scaled space). This file replays the same inputs through the C++ port, the
// input going through core's GameSettings key / axis bindings, InputLockManager and the IInputDevice seam, and compares the camera state
// of every frame bit for bit (FNV-1a 64 over the state's float bits and mode integers; the first differing frame is printed with the
// checkpoint states the reference keeps every 15 frames).
//
// The two UCRT-dependent natives (sinf / cosf in AngleAxis, Euler and Transform.RotateAround) are bound to the reference's formulation
// (the correctly rounded double rounded to float) for the gate; a separate case bounds the production binding against it.
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "nlohmann/json.hpp"

#include "ksp/cameras/camera_natives.hpp"
#include "ksp/dotnet/ucrt_libm.hpp"
#include "ksp/cameras/flight_camera.hpp"
#include "ksp/cameras/planetarium_camera.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_device.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/vessel/vessel.hpp"

using nlohmann::json;
using namespace ksp;
using ksp::cameras::CameraNativeOps;

namespace {

const std::string kData = std::string(KSPCORE_TEST_DATA_DIR) + "/";

const json& Reference() {
    static const json ref = [] {
        std::ifstream f(kData + "wpue03_reference.json", std::ios::binary);
        REQUIRE(f.good());
        return json::parse(f);
    }();
    return ref;
}

float U(uint32_t b) {
    float f;
    std::memcpy(&f, &b, 4);
    return f;
}

uint32_t B(float f) {
    uint32_t b;
    std::memcpy(&b, &f, 4);
    return b;
}

Vector3f V3(const json& j) { return Vector3f(U(j[0].get<uint32_t>()), U(j[1].get<uint32_t>()), U(j[2].get<uint32_t>())); }
Quaternionf Q4(const json& j) {
    return Quaternionf(U(j[0].get<uint32_t>()), U(j[1].get<uint32_t>()), U(j[2].get<uint32_t>()), U(j[3].get<uint32_t>()));
}

int64_t UlpDiff(float a, float b) {
    int32_t ia, ib;
    std::memcpy(&ia, &a, 4);
    std::memcpy(&ib, &b, 4);
    if (ia < 0) ia = INT32_MIN - ia;
    if (ib < 0) ib = INT32_MIN - ib;
    return static_cast<int64_t>(ia) - static_cast<int64_t>(ib);
}

// ---- the reference formulation of the UCRT-dependent natives -------------------------------------------------------------------------
float RefSinf(float x) { return static_cast<float>(std::sin(static_cast<double>(x))); }  // std-math-ok (test fixture)
float RefCosf(float x) { return static_cast<float>(std::cos(static_cast<double>(x))); }  // std-math-ok (test fixture)

Quaternionf RefAngleAxis(float angle, const Vector3f& axis) {
    float rad = angle / 360.0f;
    rad = rad * 2.0f;
    rad = rad * 3.14159265358979323846f;
    float s2 = axis.x * axis.x;
    s2 = s2 + axis.y * axis.y;
    s2 = s2 + axis.z * axis.z;
    const float mag = UnityNative::SqrtF(s2);
    if (mag > 0.000001f) {
        const float half = rad * 0.5f;
        const float w = RefCosf(half);
        const float s = RefSinf(half) / mag;
        return Quaternionf(s * axis.x, s * axis.y, s * axis.z, w);
    }
    return Quaternionf::identity();
}

Quaternionf RefNativeMul(const Quaternionf& l, const Quaternionf& r) {
    float x = l.w * r.x;
    x = x + l.x * r.w;
    x = x + l.y * r.z;
    x = x - l.z * r.y;
    float y = l.w * r.y;
    y = y + l.y * r.w;
    y = y + l.z * r.x;
    y = y - l.x * r.z;
    float z = l.w * r.z;
    z = z + l.z * r.w;
    z = z + l.x * r.y;
    z = z - l.y * r.x;
    float w = l.w * r.w;
    w = w - l.x * r.x;
    w = w - l.y * r.y;
    w = w - l.z * r.z;
    return Quaternionf(x, y, z, w);
}

Quaternionf RefEuler(const Vector3f& e) {
    const float d2r = 0.0174532924f;
    const float ex = e.x * d2r, ey = e.y * d2r, ez = e.z * d2r;
    const float hx = ex / 2.0f, hy = ey / 2.0f, hz = ez / 2.0f;
    const Quaternionf qX(RefSinf(hx), 0.0f, 0.0f, RefCosf(hx));
    const Quaternionf qY(0.0f, RefSinf(hy), 0.0f, RefCosf(hy));
    const Quaternionf qZ(0.0f, 0.0f, RefSinf(hz), RefCosf(hz));
    return RefNativeMul(RefNativeMul(qY, qX), qZ);
}

struct NativeScope {
    NativeScope() {
        CameraNativeOps::AngleAxis = RefAngleAxis;
        CameraNativeOps::Euler = RefEuler;
        CameraNativeOps::Sinf = RefSinf;
        CameraNativeOps::Cosf = RefCosf;
    }
    ~NativeScope() { CameraNativeOps::Reset(); }
};

// ---- the scripted input device ---------------------------------------------------------------------------------------------------
class ScriptDevice final : public IInputDevice {
public:
    std::set<int> held, down;
    uint32_t mbHeld = 0, mbDown = 0;
    std::map<std::string, float> axes;
    bool GetKey(KeyCode k) const override { return held.count(static_cast<int>(k)) != 0; }
    bool GetKeyDown(KeyCode k) const override { return down.count(static_cast<int>(k)) != 0; }
    bool GetKeyUp(KeyCode) const override { return false; }
    float GetAxis(const std::string& n) const override {
        const auto it = axes.find(n);
        return it == axes.end() ? 0.0f : it->second;
    }
    bool GetMouseButton(int b) const override { return ((mbHeld >> b) & 1u) != 0; }
    bool GetMouseButtonDown(int b) const override { return ((mbDown >> b) & 1u) != 0; }
    bool GetMouseButtonUp(int) const override { return false; }
    Vector3f mousePosition() const override { return Vector3f::zero(); }
    std::u16string inputString() const override { return std::u16string(); }
    std::vector<std::string> GetJoystickNames() const override { return {}; }

    void SetFrame(const json& fr) {
        held.clear();
        down.clear();
        for (const json& k : fr["keys"]) held.insert(k.get<int>());
        for (const json& k : fr["down"]) down.insert(k.get<int>());
        mbHeld = fr["mb"].get<uint32_t>();
        mbDown = fr["mbd"].get<uint32_t>();
        axes.clear();
        axes["Mouse X"] = U(fr["ax"][0].get<uint32_t>());
        axes["Mouse Y"] = U(fr["ax"][1].get<uint32_t>());
        axes["Mouse ScrollWheel"] = U(fr["ax"][2].get<uint32_t>());
    }
};

// the process-wide input state a session touches, restored afterwards
struct InputScope {
    ScriptDevice device;
    const IInputDevice* savedDevice = InputEnvironment::device;
    bool localizerCreated = false;
    InputScope() {
        GameSettings::SetDefaultValues();
        InputLockManager::Reset();
        CameraMouseLook::ResetStatics();
        InputEnvironment::device = &device;
        if (KSP::Localization::Localizer::Instance() == nullptr) {
            KSP::Localization::Localizer::Init();
            localizerCreated = true;
        }
    }
    ~InputScope() {
        InputEnvironment::device = savedDevice;
        InputLockManager::Reset();
        CameraMouseLook::ResetStatics();
        if (localizerCreated) KSP::Localization::Localizer::Shutdown();
    }
};

std::string Fnv64(const std::vector<uint32_t>& values) {
    uint64_t h = 14695981039346656037ull;
    for (uint32_t v : values) {
        for (int i = 0; i < 4; ++i) {
            h ^= static_cast<uint8_t>(v >> (8 * i));
            h *= 1099511628211ull;
        }
    }
    char buf[17];
    std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(h));
    return buf;
}

std::string Dump(const std::vector<uint32_t>& s) {
    std::ostringstream o;
    for (size_t i = 0; i < s.size(); ++i) o << (i ? " " : "") << s[i];
    return o.str();
}

// ---- the flight world fixture --------------------------------------------------------------------------------------------------------
struct VesselW {
    PartTransform tr;
    PartTransform ref;
    bool hasRef = false;
    Vector3f com, size;
    bool eva = false, landed = false;
    double ecc = 0, pea = 0, atm = 0, alt = 0, radar = 0;
    bool hasAv = false;
    Vector3f av;
};

struct FlightWorld {
    Vessel vessels[2];  // identities only: every value comes from the script
    Part part;          // identity of the part target
    VesselW w[2];
    PartTransform partTr;
    Vector3f partOffset;
    int partVessel = 0;
    bool partRoot = false;
    int active = 0;
    Vector3d bodyPos;
    double bodyRadius = 600000.0;
    bool hasTerrain = false;
    double terrain = 0.0;
    double speed = 0.0;
    Vector3d vel;
    bool hasTarget = false;
    Vector3f target;
    bool pause = false, overUI = false;
    float udt = 0.02f;
    int messages = 0;

    int IndexOf(Vessel* v) const { return v == &vessels[0] ? 0 : 1; }

    void Load(const json& s) {
        bodyPos = Vector3d(s["body"]["pos"][0].get<double>(), s["body"]["pos"][1].get<double>(), s["body"]["pos"][2].get<double>());
        bodyRadius = s["body"]["radius"].get<double>();
        hasTerrain = !s["terrain"].is_null();
        if (hasTerrain) terrain = s["terrain"].get<double>();
        for (int i = 0; i < 2; ++i) {
            const json& v = s["vessels"][static_cast<size_t>(i)];
            VesselW& x = w[i];
            x.tr.position = V3(v["pos"]);
            x.tr.rotation = Q4(v["rot"]);
            x.hasRef = !v["ref"].is_null();
            if (x.hasRef) {
                x.ref.position = x.tr.position;
                x.ref.rotation = Q4(v["ref"]);
            }
            x.com = V3(v["com"]);
            x.size = V3(v["size"]);
            x.eva = v["eva"].get<int>() != 0;
            x.landed = v["landed"].get<int>() != 0;
            x.ecc = v["ecc"].get<double>();
            x.pea = v["pea"].get<double>();
            x.atm = v["atm"].get<double>();
            x.alt = v["alt"].get<double>();
            x.radar = v["radar"].get<double>();
            x.hasAv = !v["av"].is_null();
            if (x.hasAv) x.av = V3(v["av"]);
        }
        const json& p = s["part"];
        partTr.position = V3(p["pos"]);
        partTr.rotation = Q4(p["rot"]);
        partOffset = V3(p["offset"]);
        partVessel = p["vessel"].get<int>();
        partRoot = p["root"].get<int>() != 0;
        hasTarget = !s["target"].is_null();
        if (hasTarget) target = V3(s["target"]);
        active = 0;
        speed = 0.0;
        vel = Vector3d(0.0, 0.0, 0.0);
        pause = overUI = false;
    }

    void ApplyDelta(const json& wd) {
        for (int i = 0; i < 2; ++i) {
            const std::string key = "v" + std::to_string(i);
            if (!wd.contains(key)) continue;
            const json& d = wd[key];
            VesselW& x = w[i];
            if (d.contains("dp")) {
                const Vector3f dp = V3(d["dp"]);
                x.tr.position = Vector3f(x.tr.position.x + dp.x, x.tr.position.y + dp.y, x.tr.position.z + dp.z);
            }
            if (d.contains("rot")) x.tr.rotation = Q4(d["rot"]);
            if (x.hasRef) x.ref.position = x.tr.position;
            if (d.contains("landed")) x.landed = d["landed"].get<int>() != 0;
            if (d.contains("radar")) x.radar = d["radar"].get<double>();
            if (d.contains("pea")) x.pea = d["pea"].get<double>();
            if (d.contains("av")) x.av = V3(d["av"]);
        }
        if (wd.contains("spd")) {
            speed = wd["spd"].get<double>();
            vel = Vector3d(wd["vel"][0].get<double>(), wd["vel"][1].get<double>(), wd["vel"][2].get<double>());
        }
        if (wd.contains("pause")) pause = wd["pause"].get<int>() != 0;
        if (wd.contains("overui")) overUI = wd["overui"].get<int>() != 0;
    }

    void Install() {
        FlightCameraEnvironment e;
        e.activeVessel = [this] { return &vessels[active]; };
        e.vesselTargetPosition = [this](Vector3f& p) {
            p = target;
            return hasTarget;
        };
        e.displaySpeed = [this] { return speed; };
        e.displayVelocity = [this] { return vel; };
        e.vesselTransform = [this](Vessel* v) -> const PartTransform* { return &w[IndexOf(v)].tr; };
        e.referenceTransform = [this](Vessel* v) -> const PartTransform* {
            const VesselW& x = w[IndexOf(v)];
            return x.hasRef ? &x.ref : &x.tr;
        };
        e.localCoM = [this](Vessel* v) { return w[IndexOf(v)].com; };
        e.mainBody = [this](Vessel*) { return CameraBodyFrame{bodyPos, bodyRadius}; };
        e.isEVA = [this](Vessel* v) { return w[IndexOf(v)].eva; };
        e.landedOrSplashed = [this](Vessel* v) { return w[IndexOf(v)].landed; };
        e.eccentricity = [this](Vessel* v) { return w[IndexOf(v)].ecc; };
        e.PeA = [this](Vessel* v) { return w[IndexOf(v)].pea; };
        e.atmospheresAtPeA = [this](Vessel* v) { return w[IndexOf(v)].atm; };
        e.altitude = [this](Vessel* v) { return w[IndexOf(v)].alt; };
        e.radarAltitude = [this](Vessel* v) { return w[IndexOf(v)].radar; };
        e.activeInHierarchy = [](Vessel*) { return true; };
        e.craftSize = [this](Vessel* v) { return w[IndexOf(v)].size; };
        e.partTransform = [this](Part*) -> const PartTransform* { return &partTr; };
        e.CoMOffset = [this](Part*) { return partOffset; };
        e.partVessel = [this](Part*) { return &vessels[partVessel]; };
        e.rootPart = [this](Vessel* v) -> Part* { return (partRoot && IndexOf(v) == partVessel) ? &part : nullptr; };
        e.targetRigidbody = [this](const PartTransform* t, Vector3f& av) {
            for (int i = 0; i < 2; ++i)
                if (t == &w[i].tr && w[i].hasAv) {
                    av = w[i].av;
                    return true;
                }
            return false;
        };
        e.mainBodyAt = [this](const Vector3f&) { return CameraBodyFrame{bodyPos, bodyRadius}; };
        // the fixture terrain: a sphere of radius `terrain` around the body centre (the same formula as the reference's World.raycast)
        e.raycastTerrain = [this](const Vector3f& o, const Vector3f& d, float maxDist, Vector3f& hit) {
            if (!hasTerrain) return false;
            const double ox = static_cast<double>(o.x) - bodyPos.x, oy = static_cast<double>(o.y) - bodyPos.y, oz = static_cast<double>(o.z) - bodyPos.z;
            const double dx = d.x, dy = d.y, dz = d.z;
            const double b = ox * dx + oy * dy + oz * dz;
            const double c = ox * ox + oy * oy + oz * oz - terrain * terrain;
            const double disc = b * b - c;
            if (disc < 0.0) return false;
            const double t = -b - std::sqrt(disc);  // std-math-ok (test fixture)
            if (t < 0.0 || t > static_cast<double>(maxDist)) return false;
            hit = Vector3f(static_cast<float>(o.x + dx * t), static_cast<float>(o.y + dy * t), static_cast<float>(o.z + dz * t));
            return true;
        };
        e.pause = [this] { return pause; };
        e.uiShowing = [] { return true; };
        e.pointerOverUI = [this] { return overUI; };
        e.unscaledDeltaTime = [this] { return udt; };
        e.postScreenMessage = [this](const std::string&, float) { ++messages; };
        FlightCamera::env = e;
    }
};


std::vector<uint32_t> FlightState(const FlightCamera& fc, const FlightWorld& fw) {
    const cameras::CameraTransform& cam = fc.GetCameraTransform();
    const cameras::CameraTransform& pivot = fc.GetPivot();
    const Vector3f cp = cam.position(), pp = pivot.position();
    const Quaternionf cr = cam.rotation(), pr = pivot.rotation();
    const float fl[] = {cp.x, cp.y, cp.z, cr.x, cr.y, cr.z, cr.w, pp.x, pp.y, pp.z, pr.x, pr.y, pr.z, pr.w,
                        fc.frameOfReference.x, fc.frameOfReference.y, fc.frameOfReference.z, fc.frameOfReference.w,
                        fc.camPitch, fc.camHdg, fc.distance, fc.endPitch, fc.FoRlerp, fc.FieldOfView, fc.offsetHdg, fc.offsetPitch,
                        fc.cameraAlt, fc.minHeight, fc.terrainPitch, fc.localPitch};
    std::vector<uint32_t> out;
    for (float f : fl) out.push_back(B(f));
    out.push_back(static_cast<uint32_t>(fc.mode));
    out.push_back(static_cast<uint32_t>(fc.autoMode));
    out.push_back(static_cast<uint32_t>(fc.targetMode));
    out.push_back(static_cast<uint32_t>(fc.FoRMode));
    out.push_back(static_cast<uint32_t>(fw.messages));
    return out;
}

struct SessionResult {
    int firstBad = -1;
    std::vector<uint32_t> got;
    size_t frames = 0;
};

SessionResult RunFlight(const json& s) {
    SessionResult r;
    InputScope input;
    FlightWorld fw;
    fw.Load(s);
    fw.Install();
    const float depth = U(s["depth"].get<uint32_t>());
    FlightCamera::env.cameraDepthToUnlock = [depth] { return depth; };
    {
        FlightCamera fc;
        CameraManager cm;
        cm.Awake();
        fc.Awake();
        fc.Start();
        fc.Startup();
        const json& expect = s["expect"];
        auto check = [&](size_t i) {
            std::vector<uint32_t> st = FlightState(fc, fw);
            if (const char* dump = std::getenv("WPUE03_DUMP"); dump != nullptr && s["name"].get<std::string>() == dump) {
                std::ofstream o("/tmp/wpue03_cpp_dump.txt", i == 0 ? std::ios::trunc : std::ios::app);
                o << Dump(st) << "\n";
            }
            if (r.firstBad < 0 && Fnv64(st) != expect[i].get<std::string>()) {
                r.firstBad = static_cast<int>(i);
                r.got = st;
            }
            ++r.frames;
        };
        check(0);
        size_t i = 1;
        for (const json& fr : s["frames"]) {
            fw.ApplyDelta(fr["w"]);
            input.device.SetFrame(fr);
            const int dbl = fr["dbl"].get<int>();
            FlightCamera::env.mouseDoubleClick = [dbl](int b) { return ((dbl >> b) & 1) != 0; };
            fw.udt = U(fr["dt"].get<uint32_t>());
            for (const json& c : fr["cmd"]) {
                const std::string name = c[0].get<std::string>();
                if (name == "setMode") fc.setMode(static_cast<FlightCamera::Modes>(c[1].get<int>()));
                else if (name == "setModeImmediate") fc.setModeImmediate(static_cast<FlightCamera::Modes>(c[1].get<int>()));
                else if (name == "SetDistance") fc.SetDistance(U(c[1].get<uint32_t>()));
                else if (name == "SetDistanceImmediate") fc.SetDistanceImmediate(U(c[1].get<uint32_t>()));
                else if (name == "SetFoV") fc.SetFoV(U(c[1].get<uint32_t>()));
                else if (name == "SetTargetPart") fc.SetTargetPart(&fw.part);
                else if (name == "ClearTarget") FlightCamera::ClearTarget();
                else if (name == "TargetActiveVessel") fc.TargetActiveVessel();
                else if (name == "TargetDestroyed") fc.OnTargetDestroyed();
                else if (name == "SwitchVessel") {
                    fw.active = 1 - fw.active;
                    fc.OnVesselChange(&fw.vessels[fw.active]);
                    fc.SetTargetVessel(&fw.vessels[fw.active]);
                } else if (name == "Map") {
                    if (c[1].get<int>() != 0)
                        cm.SetCameraMap();
                    else
                        cm.SetCameraFlight();
                } else {
                    FAIL("unknown command " << name);
                }
            }
            cm.Update();
            fc.LateUpdate();
            check(i++);
        }
        cm.OnDestroy();
    }
    FlightCamera::env = FlightCameraEnvironment{};
    return r;
}

// ---- the map fixture -------------------------------------------------------------------------------------------------------------
std::vector<uint32_t> MapState(const PlanetariumCamera& pc, const std::vector<MapObject*>& all, int messages) {
    const cameras::CameraTransform& cam = pc.GetCameraTransform();
    const cameras::CameraTransform& pivot = pc.GetPivot();
    const Vector3f cp = cam.position(), pp = pivot.position();
    const Quaternionf cr = cam.rotation(), pr = pivot.rotation();
    const float fl[] = {cp.x, cp.y, cp.z, cr.x, cr.y, cr.z, cr.w, pp.x, pp.y, pp.z, pr.x, pr.y, pr.z, pr.w,
                        pc.cameraVel.x, pc.cameraVel.y, pc.cameraVel.z, pc.camPitch, pc.camHdg, pc.distance, pc.minRadiusDistance};
    std::vector<uint32_t> out;
    for (float f : fl) out.push_back(B(f));
    int ti = -1;
    for (size_t k = 0; k < pc.targets.size(); ++k)
        if (pc.targets[k] == pc.target) ti = static_cast<int>(k);
    (void)all;
    out.push_back(static_cast<uint32_t>(ti));
    out.push_back(static_cast<uint32_t>(messages));
    out.push_back(pc.enabled ? 1u : 0u);
    return out;
}

SessionResult RunMap(const json& s) {
    SessionResult r;
    InputScope input;
    std::vector<std::unique_ptr<MapObject>> objs;
    std::vector<MapObject*> all;
    for (size_t k = 0; k < s["targets"].size(); ++k) {
        const json& t = s["targets"][k];
        auto m = std::make_unique<MapObject>();
        m->name = t["name"].get<std::string>();
        m->isBody = t["body"].get<int>() != 0;
        m->isVessel = t["vessel"].get<int>() != 0;
        m->bodyRadius = t["radius"].get<double>();
        m->semiMajorAxis = t["sma"].get<double>();
        m->sphereOfInfluence = t["soi"].get<double>();
        m->transform.position = V3(s["poses"][k]["pos"]);
        m->transform.rotation = Q4(s["poses"][k]["rot"]);
        all.push_back(m.get());
        objs.push_back(std::move(m));
    }
    int messages = 0;
    bool pause = false;
    float dt = 0.02f;
    float ira = U(s["ira"].get<uint32_t>());
    MapObject* activeVessel = s["active_vessel"].get<int>() >= 0 ? all[static_cast<size_t>(s["active_vessel"].get<int>())] : nullptr;
    PlanetariumCameraEnvironment e;
    e.pause = [&pause] { return pause; };
    e.deltaTime = [&dt] { return dt; };
    e.inverseRotAngle = [&ira] { return static_cast<double>(ira); };
    e.activeVesselMapObject = [&activeVessel] { return activeVessel; };
    e.homeBodyMapObject = [&all, &s] { return all[static_cast<size_t>(s["home"].get<int>())]; };
    e.postScreenMessage = [&messages](const std::string&, float) { ++messages; };
    PlanetariumCamera::env = e;
    {
        PlanetariumCamera pc;
        pc.Awake();
        pc.targets = all;
        pc.TabSwitchTargets = s["tab"].get<int>() != 0;
        pc.target = all[static_cast<size_t>(s["initial"].get<int>())];
        pc.Start();
        const json& expect = s["expect"];
        auto check = [&](size_t i) {
            std::vector<uint32_t> st = MapState(pc, all, messages);
            if (r.firstBad < 0 && Fnv64(st) != expect[i].get<std::string>()) {
                r.firstBad = static_cast<int>(i);
                r.got = st;
            }
            ++r.frames;
        };
        check(0);
        size_t i = 1;
        for (const json& fr : s["frames"]) {
            for (int t = 0; t < 3; ++t) {
                const std::string key = "p" + std::to_string(t);
                if (!fr["w"].contains(key)) continue;
                const Vector3f d = V3(fr["w"][key]);
                Vector3f& p = all[static_cast<size_t>(t)]->transform.position;
                p = Vector3f(p.x + d.x, p.y + d.y, p.z + d.z);
            }
            if (fr["w"].contains("ira")) ira = U(fr["w"]["ira"].get<uint32_t>());
            input.device.SetFrame(fr);
            dt = U(fr["dt"].get<uint32_t>());
            for (const json& c : fr["cmd"]) {
                const std::string name = c[0].get<std::string>();
                if (name == "SetTargetIdx") pc.SetTarget(c[1].get<int>());
                else if (name == "SetDistance") pc.SetDistance(U(c[1].get<uint32_t>()));
                else if (name == "Deactivate") pc.Deactivate();
                else if (name == "Activate") pc.Activate();
                else if (name == "RemoveVessel") {
                    pc.RemoveTarget(all[2]);
                    if (activeVessel == all[2]) activeVessel = nullptr;
                } else if (name == "Pause") pause = c[1].get<int>() != 0;
                else FAIL("unknown command " << name);
            }
            pc.LateUpdate();
            check(i++);
        }
    }
    PlanetariumCamera::env = PlanetariumCameraEnvironment{};
    return r;
}

void ReportMismatch(const json& s, const SessionResult& r) {
    std::ostringstream o;
    o << s["name"].get<std::string>() << ": frame " << r.firstBad << " differs\n  C++: " << Dump(r.got);
    // the nearest checkpoint at or before the frame
    for (int k = r.firstBad; k >= 0; --k) {
        const std::string key = std::to_string(k);
        if (s["checkpoints"].contains(key)) {
            std::vector<uint32_t> ref = s["checkpoints"][key].get<std::vector<uint32_t>>();
            o << "\n  reference checkpoint " << k << ": " << Dump(ref);
            break;
        }
    }
    MESSAGE(o.str());
}

}  // namespace

TEST_CASE("WP-UE-03 FlightCamera: every mode against the independent reference, 0 ULP") {
    NativeScope natives;
    const json& ref = Reference();
    std::map<std::string, std::pair<int, int>> perMode;  // sessions, frames
    int bad = 0;
    size_t frames = 0;
    for (const json& s : ref["flight"]) {
        const SessionResult r = RunFlight(s);
        frames += r.frames;
        auto& pm = perMode[s["mode"].get<std::string>()];
        pm.first++;
        pm.second += static_cast<int>(r.frames);
        if (r.firstBad >= 0) {
            ++bad;
            if (bad <= 3) ReportMismatch(s, r);
        }
    }
    for (const auto& [m, v] : perMode) MESSAGE(m << ": " << v.first << " sessions, " << v.second << " frames");
    CHECK(bad == 0);
    CHECK(frames > 9000);
    CHECK(perMode.size() == 5);
}

TEST_CASE("WP-UE-03 PlanetariumCamera: map sessions against the independent reference, 0 ULP") {
    NativeScope natives;
    const json& ref = Reference();
    int bad = 0;
    size_t frames = 0;
    for (const json& s : ref["map"]) {
        const SessionResult r = RunMap(s);
        frames += r.frames;
        if (r.firstBad >= 0) {
            ++bad;
            if (bad <= 3) ReportMismatch(s, r);
        }
    }
    MESSAGE("MAP: " << ref["map"].size() << " sessions, " << frames << " frames");
    CHECK(bad == 0);
    CHECK(frames > 1500);
}

TEST_CASE("WP-UE-03 camera natives: the production (UCRT sinf / cosf) bindings against the reference formulation the gate binds") {
    // the gate binds CameraNativeOps to RefAngleAxis / RefEuler / RefSinf / RefCosf (an independent reference cannot reproduce the UCRT
    // single-precision sinf / cosf); this bounds what the substitution hides
    int64_t worstAA = 0, worstEuler = 0, worstSin = 0, n = 0;
    const Vector3f axes[] = {Vector3f(0.0f, 1.0f, 0.0f), Vector3f(1.0f, 0.0f, 0.0f), Vector3f(0.6f, 0.0f, 0.8f)};
    for (const Vector3f& ax : axes) {
        for (float a = -720.0f; a <= 720.0f; a += 0.73f) {
            const Quaternionf p = UnityNative::AngleAxis(a, ax), q = RefAngleAxis(a, ax);
            const Vector3f e(a * 0.01f, 0.005f * a, -0.0025f * a);  // the wobble's Euler angles are small (degrees)
            const Quaternionf pe = UnityNative::Euler(e), qe = RefEuler(e);
            const float pv[4] = {p.x, p.y, p.z, p.w}, qv[4] = {q.x, q.y, q.z, q.w};
            const float pev[4] = {pe.x, pe.y, pe.z, pe.w}, qev[4] = {qe.x, qe.y, qe.z, qe.w};
            for (int i = 0; i < 4; i++) {
                worstAA = std::max<int64_t>(worstAA, std::llabs(UlpDiff(pv[i], qv[i])));
                worstEuler = std::max<int64_t>(worstEuler, std::llabs(UlpDiff(pev[i], qev[i])));
                n++;
            }
            const float x = a * 0.00872664626f;  // the half angle of RotateAround (radians)
            worstSin = std::max<int64_t>(worstSin, std::llabs(UlpDiff(ksp::dotnet::NativeSinf(x), RefSinf(x))));
            worstSin = std::max<int64_t>(worstSin, std::llabs(UlpDiff(ksp::dotnet::NativeCosf(x), RefCosf(x))));
        }
    }
    MESSAGE("AngleAxis worst " << worstAA << " ULP, Euler worst " << worstEuler << " ULP, sinf / cosf worst " << worstSin << " ULP over "
                               << n << " components each");
    CHECK(worstAA <= 2);
    CHECK(worstEuler <= 2);
    CHECK(worstSin <= 1);
}

TEST_CASE("WP-UE-03 camera transform model: parenting, Rotate and SetRotation keep the world pose") {
    using cameras::CameraTransform;
    NativeScope natives;
    PartTransform parent;
    parent.position = Vector3f(10.0f, -4.0f, 2.5f);
    parent.rotation = UnityNative::Normalize(Quaternionf(0.1f, 0.7f, -0.2f, 0.68f));
    CameraTransform pivot;
    pivot.localPosition = Vector3f(1.0f, 2.0f, 3.0f);
    pivot.SetParent(&parent, true);  // world (1, 2, 3) kept
    const Vector3f wp = pivot.position();
    CHECK(std::fabs(wp.x - 1.0f) < 1e-5f);
    CHECK(std::fabs(wp.y - 2.0f) < 1e-5f);
    CHECK(std::fabs(wp.z - 3.0f) < 1e-5f);
    const Quaternionf target = RefAngleAxis(33.0f, Vector3f(0.0f, 1.0f, 0.0f));
    pivot.SetRotation(target);
    const Quaternionf got = pivot.rotation();
    CHECK(std::fabs(got.x - target.x) < 1e-6f);
    CHECK(std::fabs(got.y - target.y) < 1e-6f);
    CHECK(std::fabs(got.w - target.w) < 1e-6f);
    // Rotate(Vector3.up, 90, World) on an identity root turns forward into right
    CameraTransform t;
    t.Rotate(Vector3f(0.0f, 1.0f, 0.0f), 90.0f, CameraTransform::Space::World);
    const Vector3f f = t.forward();
    CHECK(std::fabs(f.x - 1.0f) < 1e-6f);
    CHECK(std::fabs(f.z) < 1e-6f);
}
