// WP-47b: the VAB / SPH and space center cameras and the camera shake against the independent Python reference
// tools/wp47b/camera_reference.py -> tests/data/wp47b_reference.json (seeded scripted sessions; every value of every frame bit for bit).
// Input goes through core's GameSettings bindings, InputLockManager and the IInputDevice seam. The UCRT-dependent natives (AngleAxis,
// Euler) are bound to the reference's formulation, as in test_cameras.cpp.
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "nlohmann/json.hpp"

#include "ksp/cameras/camera_fx.hpp"
#include "ksp/cameras/camera_natives.hpp"
#include "ksp/cameras/camera_prefabs.hpp"
#include "ksp/cameras/editor_camera.hpp"
#include "ksp/cameras/flight_camera.hpp"
#include "ksp/cameras/space_center_camera.hpp"
#include "ksp/core/unity_time.hpp"
#include "ksp/editor/editor_geometry.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_device.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/unity/quaternion_native.hpp"

using nlohmann::json;
using namespace ksp;
using namespace ksp::cameras;

namespace {

const json& Reference() {
    static const json ref = [] {
        std::ifstream f(std::string(KSPCORE_TEST_DATA_DIR) + "/wp47b_reference.json", std::ios::binary);
        REQUIRE(f.good());
        return json::parse(f);
    }();
    return ref;
}

float U(const json& j) {
    const uint32_t b = j.get<uint32_t>();
    float f;
    std::memcpy(&f, &b, 4);
    return f;
}
double D(const json& j) {
    const uint64_t b = j.get<uint64_t>();
    double d;
    std::memcpy(&d, &b, 8);
    return d;
}
uint32_t B(float f) {
    uint32_t b;
    std::memcpy(&b, &f, 4);
    return b;
}
Vector3f V3(const json& j) { return Vector3f(U(j[0]), U(j[1]), U(j[2])); }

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
        axes["Mouse X"] = U(fr["ax"][0]);
        axes["Mouse Y"] = U(fr["ax"][1]);
        axes["Mouse ScrollWheel"] = U(fr["ax"][2]);
        InputLockManager::RemoveControlLock("script");
        const uint64_t lock = fr["lock"].get<uint64_t>();
        if (lock != 0) InputLockManager::SetControlLock(static_cast<ControlTypes>(lock), "script");
    }
};

// the process-wide state a case touches, restored afterwards
struct Scope {
    ScriptDevice device;
    const IInputDevice* savedDevice = InputEnvironment::device;
    const float savedDelta = Time::deltaTime;
    Scope() {
        CameraNativeOps::AngleAxis = RefAngleAxis;
        CameraNativeOps::Euler = RefEuler;
        GameSettings::SetDefaultValues();
        InputLockManager::Reset();
        CameraMouseLook::ResetStatics();
        InputEnvironment::device = &device;
    }
    ~Scope() {
        CameraNativeOps::Reset();
        InputEnvironment::device = savedDevice;
        InputLockManager::Reset();
        CameraMouseLook::ResetStatics();
        CameraFXCollection::realtimeSinceStartup = nullptr;
        Time::deltaTime = savedDelta;
    }
};

// -1 when equal, else the first index that differs
int FirstDiff(const std::vector<uint32_t>& got, const json& want) {
    if (got.size() != want.size()) return 1000;
    for (size_t i = 0; i < got.size(); ++i)
        if (got[i] != want[i].get<uint32_t>()) return static_cast<int>(i);
    return -1;
}

std::vector<uint32_t> Bits(std::initializer_list<float> v) {
    std::vector<uint32_t> out;
    for (float f : v) out.push_back(B(f));
    return out;
}

std::vector<uint32_t> State(const EditorCameraController& c) {
    const Vector3f p = c.position(), pp = c.pivotPosition();
    const Quaternionf r = c.rotation(), pr = c.pivotRotation();
    return Bits({p.x, p.y, p.z, r.x, r.y, r.z, r.w, pp.x, pp.y, pp.z, pr.x, pr.y, pr.z, pr.w, c.camPitch, c.camHdg, c.scrollHeight,
                 c.clampedScrollHeight, c.distance, c.endPos.x, c.endPos.y, c.endPos.z});
}

const EditorCameraBoundsPrefab& BoundsOf(bool sph, int level) {
    static const EditorCameraBoundsPrefab all[6] = {kEditorBoundsVAB0, kEditorBoundsVAB1, kEditorBoundsVAB2,
                                                    kEditorBoundsSPH0, kEditorBoundsSPH1, kEditorBoundsSPH2};
    return all[(sph ? 3 : 0) + level];
}

}  // namespace

TEST_CASE("WP-47b VABCamera and SPHCamera: scripted sessions against the independent reference, 0 ULP") {
    Scope scope;
    size_t frames = 0, mismatches = 0;
    for (const json& s : Reference()["editor"]) {
        InputLockManager::Reset();
        CameraMouseLook::ResetStatics();
        const bool sph = s["sph"].get<bool>();
        const EditorCameraBoundsPrefab& b = BoundsOf(sph, s["bounds"].get<int>());
        EditorBounds bounds;
        bounds.cameraStartDistance = b.cameraStartDistance;
        bounds.cameraMaxDistance = b.cameraMaxDistance;
        bounds.cameraMinDistance = b.cameraMinDistance;
        bounds.cameraOffsetBounds = Bounds(Vector3f(b.offsetCenter[0], b.offsetCenter[1], b.offsetCenter[2]),
                                           Vector3f(b.offsetExtent[0] * 2.0f, b.offsetExtent[1] * 2.0f, b.offsetExtent[2] * 2.0f));
        bounds.rootPartSpawnPoint = Vector3f(b.rootPartSpawnPoint[0], b.rootPartSpawnPoint[1], b.rootPartSpawnPoint[2]);
        REQUIRE(EditorBounds::Instance == nullptr);
        bounds.Awake();
        {
            std::unique_ptr<EditorCameraController> cam;
            if (sph)
                cam = std::make_unique<SPHCamera>();
            else
                cam = std::make_unique<VABCamera>();
            json ship = s["ship"];
            bool ui = false;
            cam->env.pointerOverUI = [&ui] { return ui; };
            cam->env.partCount = [&ship] { return ship["parts"].get<int>(); };
            cam->env.craftCenter = [&ship] { return V3(ship["center"]); };
            cam->env.craftSize = [&ship] { return V3(ship["size"]); };
            cam->env.scenarioNonResumable = [&ship] { return ship["scenario"].get<bool>(); };
            cam->Start();
            CHECK(FirstDiff(State(*cam), s["start"]) == -1);
            int n = 0;
            for (const json& fr : s["frames"]) {
                scope.device.SetFrame(fr);
                ui = fr["ui"].get<bool>();
                Time::deltaTime = U(fr["dt"]);
                if (fr.contains("event")) {
                    if (fr["event"] == "restart") {
                        events::GameEvents::onEditorRestart.Fire();
                    } else {
                        ship = fr["ship"];
                        events::GameEvents::onEditorLoad.Fire(nullptr, static_cast<KSP::UI::Screens::CraftBrowserDialog_LoadType>(0));
                    }
                }
                cam->Frame();
                ++frames;
                const int d = FirstDiff(State(*cam), fr["state"]);
                if (d != -1) {
                    ++mismatches;
                    INFO("sph ", sph, " frame ", n, " first differing value ", d);
                    REQUIRE(d == -1);
                }
                ++n;
            }
        }
        bounds.OnDestroy();
    }
    CHECK(frames == 24 * 120);
    CHECK(mismatches == 0);
}

TEST_CASE("WP-47b SpaceCenterCamera2: scripted sessions against the independent reference, 0 ULP") {
    Scope scope;
    size_t frames = 0;
    for (const json& s : Reference()["ksc"]) {
        InputLockManager::Reset();
        CameraMouseLook::ResetStatics();
        SpaceCenterCamera2 cam;
        if (s["rover"].get<bool>()) cam.mode = SpaceCenterCamera2::CameraMode::Rover;
        cam.useAlphaNumKeysFactor = s["alpha"].get<bool>();
        bool ui = false;
        cam.env.pointerOverUI = [&ui] { return ui; };
        cam.env.surfaceHeight = [](const Vector3f& p) {
            return 64.0 + 0.001 * static_cast<double>(p.x) - 0.002 * static_cast<double>(p.z);
        };
        cam.Start();
        int n = 0;
        for (const json& fr : s["frames"]) {
            scope.device.SetFrame(fr);
            ui = fr["ui"].get<bool>();
            Time::deltaTime = U(fr["dt"]);
            cam.Update();
            const Vector3f p = cam.position();
            const Quaternionf r = cam.rotation();
            const auto state = Bits({p.x, p.y, p.z, r.x, r.y, r.z, r.w, cam.zoom, cam.rotationAngle, cam.elevationAngle, cam.altitude,
                                     cam.mousePitch, cam.speed, cam.pos.x, cam.pos.y, cam.pos.z});
            const int d = FirstDiff(state, fr["state"]);
            INFO("frame ", n, " first differing value ", d);
            REQUIRE(d == -1);
            ++frames;
            ++n;
        }
    }
    CHECK(frames == 15 * 120);
}

TEST_CASE("WP-47b camera shake over a scripted launch against the independent reference, 0 ULP") {
    Scope scope;
    PhysicsGlobals pg;
    pg.physicsDatabaseFilename = std::string(KSPCORE_TEST_DATA_DIR) + "/../../testdata/GameData-mirror/Physics.cfg";
    pg.Awake("");
    REQUIRE(pg.LoadDatabase());
    const json& phys = Reference()["physics"];
    CHECK(PhysicsGlobals::AeroFXVelocityExponent() == phys["aeroFXVelocityExponent"].get<double>());
    CHECK(PhysicsGlobals::AeroFXDensityFadeStart() == phys["aeroFXDensityFadeStart"].get<double>());
    CHECK(PhysicsGlobals::AeroFXMachFXFadeStart() == static_cast<float>(phys["aeroFXMachFXFadeStart"].get<double>()));
    size_t frames = 0;
    for (const json& s : Reference()["launch"]) {
        float now = 100.0f;
        CameraFXCollection::realtimeSinceStartup = [&now] { return now; };
        CameraFX stack;
        REQUIRE(CameraFX::Instance == nullptr);
        stack.Awake();
        size_t draw = 0;
        CameraShakeVessel vessel;
        AeroCameraVessel air;
        bool map = false;
        FlightCameraFX fx;
        fx.instanceID = 7;
        fx.env.randomValue = [&] { return U(s["draws"][draw++]); };
        fx.env.activeVessel = [&](CameraShakeVessel& v) {
            v = vessel;
            return true;
        };
        fx.env.mapEnabled = [&] { return map; };
        fx.Start();
        AerodynamicsFXCamera aero;
        aero.instanceID = 7;
        aero.activeVessel = [&](AeroCameraVessel& v) {
            v = air;
            return true;
        };
        aero.mapEnabled = [&] { return map; };
        aero.Awake();
        aero.Start();
        const float external = U(s["cameraFxExternal"]), internal = U(s["cameraFxInternal"]);
        const Vector3f basePos = V3(s["basePos"]), ivaPos = V3(s["ivaPos"]);
        const Quaternionf baseRot(U(s["baseRot"][0]), U(s["baseRot"][1]), U(s["baseRot"][2]), U(s["baseRot"][3]));
        int n = 0;
        for (const json& fr : s["frames"]) {
            Time::deltaTime = U(fr["dt"]);
            now = U(fr["now"]);
            map = fr["map"].get<bool>();
            const json& v = fr["vessel"];
            vessel.dead = v["dead"].get<bool>();
            vessel.geeForce = static_cast<double>(U(v["g"]));
            vessel.gThresh = U(v["gThresh"]);
            vessel.presThresh = U(v["presThresh"]);
            vessel.landedOrSplashed = v["landed"].get<bool>();
            vessel.horizontalSrfSpeed = static_cast<double>(U(v["hspeed"]));
            vessel.flying = v["flying"].get<bool>();
            vessel.indicatedAirSpeed = static_cast<double>(U(v["ias"]));
            vessel.thrusters.clear();
            for (const json& t : v["thrusters"]) vessel.thrusters.push_back({U(t[0]), static_cast<EngineType>(t[1].get<int>())});
            const json& a = fr["aero"];
            air.dead = a["dead"].get<bool>();
            air.atmDensity = D(a["atm"]);
            air.packed = a["packed"].get<bool>();
            air.speed = D(a["speed"]);
            air.mach = D(a["mach"]);
            for (const json& e : fr["events"]) {
                const std::string type = e["type"].get<std::string>();
                if (type == "explosion")
                    fx.Explosion(U(e["distance"]), U(e["magnitude"]));
                else if (type == "splashdown")
                    fx.Splashdown(static_cast<double>(U(e["vspeed"])));
                else if (type == "collision")
                    fx.FlightEvent(FlightEvents::COLLISION, U(e["param"]));
                else
                    fx.FlightEvent(type == "separation"     ? FlightEvents::STAGESEPARATION
                                   : type == "undock"       ? FlightEvents::UNDOCK
                                   : type == "jointbreak"   ? FlightEvents::JOINTBREAK
                                   : type == "overg"        ? FlightEvents::OVERG
                                   : type == "overpressure" ? FlightEvents::OVERPRESSURE
                                                            : FlightEvents::OVERHEAT,
                                   0.0f);
            }
            aero.Update();
            fx.LateUpdate();
            aero.LateUpdate();
            const float ext01 = external * 1.0f, ext06 = static_cast<float>(static_cast<double>(0.06f) * static_cast<double>(external));
            const float in001 = static_cast<float>(static_cast<double>(0.01f) * static_cast<double>(internal));
            const float in01 = static_cast<float>(static_cast<double>(0.1f) * static_cast<double>(internal));
            const Vector3f cp = stack.FX.GetLocalPositionFX(basePos, ext01, Views::FlightExternal);
            const Quaternionf cr = stack.FX.GetLocalRotationFX(baseRot, ext06, Views::FlightExternal);
            const Vector3f ip = stack.FX.GetLocalPositionFX(ivaPos, in001, Views::FlightInternal);
            const Quaternionf ir = stack.FX.GetLocalRotationFX(baseRot, in01, Views::FlightInternal);
            stack.FX.EndOfFrame();
            const auto state = Bits({cp.x, cp.y, cp.z, cr.x, cr.y, cr.z, cr.w, ip.x, ip.y, ip.z, ir.x, ir.y, ir.z, ir.w,
                                     fx.GForce->amplitude, fx.GForce->frequency, fx.GroundRoll->amplitude, fx.GroundRoll->frequency,
                                     fx.AtmoFlight->amplitude, fx.AtmoFlight->frequency, fx.EngineVibration->amplitude,
                                     fx.EngineVibration->frequency, aero.machCameraFX->amplitude, aero.machCameraFX->frequency,
                                     aero.reentryCameraFX->amplitude, aero.FxScalar});
            const int d = FirstDiff(state, fr["out"]);
            INFO("frame ", n, " first differing value ", d);
            REQUIRE(d == -1);
            REQUIRE(stack.FX.Count() == fr["count"].get<int>());
            ++frames;
            ++n;
        }
    }
    CHECK(frames == 5 * 330);
}
