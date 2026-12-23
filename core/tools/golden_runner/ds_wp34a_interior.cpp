// golden.wp34a_interior (WP-34a): the cockpit interiors of every INTERNAL of the game data built by core, then the scenario of
// core/tests/data/wp34a_scenario.txt (inputs only; written by tools/wp34a/scenario.py) run through the seats, instruments, buttons, nav
// ball and interior camera. The golden core/tests/data/wp34a_interior.json is computed by tools/wp34a/interior_reference.py from the
// cfg files, the same scenario and the decompiled C#, never from core's output.
#include <cmath>
#include <cstdint>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "ksp/cameras/flight_camera.hpp"
#include "ksp/celestial/celestial_body.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "datasets.hpp"
#include "game_root.hpp"
#include "golden_json.hpp"

#include "ksp/core/unity_time.hpp"
#include "ksp/database/game_data.hpp"
#include "ksp/input/flight_input_handler.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/input/input_device.hpp"
#include "ksp/interior/interior_system.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/orbit/orbit_driver.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/physics/physics_globals.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/vessel/action_group_list.hpp"
#include "ksp/vessel/vessel.hpp"

using namespace ksp;
using golden::Cell;
using golden::ColType;
using golden::Table;
using interior::InternalModel;

namespace {

using Row = std::vector<Cell>;

// key columns first; "name:t" with t = s (str), i (i64), f (f32), d (f64)
Table Make(const char* name, size_t keys, const char* columns) {
    Table t(name, name);
    std::istringstream in(columns);
    for (std::string c; in >> c;) {
        const std::string n = c.substr(0, c.size() - 2);
        const char k = c.back();
        if (t.key.size() < keys) t.key.push_back(n);
        t.Col(n, k == 's' ? ColType::Str : k == 'i' ? ColType::I64 : k == 'f' ? ColType::F32 : ColType::F64);
    }
    return t;
}
void Put(Row& r, const Vector3f& v) {
    r.emplace_back(v.x);
    r.emplace_back(v.y);
    r.emplace_back(v.z);
}
// q and -q are one rotation: the first of w, x, y, z that is clearly non-zero is made positive (the reference does the same)
void PutQ(Row& r, const Quaternionf& q) {
    double s = 1.0;
    for (const float c : {q.w, q.x, q.y, q.z})
        if (c > 1e-3f || c < -1e-3f) {
            s = c < 0.0f ? -1.0 : 1.0;
            break;
        }
    r.emplace_back(s * q.x);
    r.emplace_back(s * q.y);
    r.emplace_back(s * q.z);
    r.emplace_back(s * q.w);
}

struct Tables {
    Table counts = Make("counts", 1, "what:s value:i");
    Table parts = Make("parts", 1, "part:s internal:s crew_capacity:i seats:i");
    Table spaces = Make("spaces", 1, "space:s model_data:i sx:f sy:f sz:f hx:f hy:f hz:f hsx:f hsy:f hsz:f");
    Table meshes = Make("meshes", 3, "space:s prop:i index:i url:s px:f py:f pz:f sx:f sy:f sz:f qx:d qy:d qz:d qw:d");
    Table props = Make("props", 2, "space:s prop:i name:s has_model:i px:f py:f pz:f rx:f ry:f rz:f rw:f sx:f sy:f sz:f modules:s");
    Table seats = Make("seats", 2, "space:s seat:i prop:i transform:s helmet:i ex:f ey:f ez:f sx:f sy:f sz:f ox:f oy:f oz:f camera:s");
    Table colliders = Make("colliders", 3, "space:s prop:i node:s taps:i double_taps:i drags:i");
    Table assign = Make("assign", 2, "case:s step:i op:s crew:s seats:s");
    Table state = Make("state", 2, "space:s frame:i throttle:f speed_mode:i");
    Table outputs = Make("outputs", 6, "space:s frame:i prop:i kind:i target:s base:s value:f v0:f v1:f v2:f v3:f active:i text:s");
    Table hands = Make("hands", 6, "space:s frame:i prop:i kind:i target:s base:s value:f qx:d qy:d qz:d qw:d");
    Table nav = Make("nav", 3, "case:i kind:i target:s active:i qx:d qy:d qz:d qw:d");
    Table camin = Make("camin", 1, "female:i ok:i px:f py:f pz:f sx:f sy:f sz:f qx:d qy:d qz:d qw:d");
    Table camera = Make("camera", 2, "female:i step:i pitch:f rot:f zoom:f fov:f px:d py:d pz:d qx:d qy:d qz:d qw:d");
};

struct Frame {
    std::vector<double> v;
};
struct Button {
    int frame;
    std::string kind, space, target;
    float dx, dy;
};

struct Device final : IInputDevice {
    std::vector<double> cam{0.02, 0, 0, 0, 0, 0};
    bool GetKey(KeyCode) const override { return false; }
    bool GetKeyDown(KeyCode) const override { return false; }
    bool GetKeyUp(KeyCode) const override { return false; }
    float GetAxis(const std::string& a) const override {
        if (a == "Mouse X") return static_cast<float>(cam[2]);
        if (a == "Mouse Y") return static_cast<float>(cam[3]);
        if (a == "Mouse ScrollWheel") return static_cast<float>(cam[4]);
        return 0.0f;
    }
    bool GetMouseButton(int b) const override { return (b == 1 && cam[1] != 0) || (b == 2 && cam[5] != 0); }
    bool GetMouseButtonDown(int) const override { return false; }
    bool GetMouseButtonUp(int) const override { return false; }
    Vector3f mousePosition() const override { return Vector3f(0, 0, 0); }
    std::u16string inputString() const override { return std::u16string(); }
    std::vector<std::string> GetJoystickNames() const override { return {}; }
};

std::shared_ptr<InternalModel> Build(interior::Library& lib, const interior::Definition& space) {
    auto m = std::make_shared<InternalModel>();
    m->library = &lib;
    m->Instantiate(space);
    return m;
}

void Meshes(Tables& t, const std::string& space, int prop, const std::vector<interior::ModelEntry>& entries) {
    for (size_t i = 0; i < entries.size(); ++i) {
        const interior::ModelEntry& e = entries[i];
        Row r{space, prop, static_cast<int>(i), e.url};
        Put(r, e.position);
        Put(r, e.scale);
        PutQ(r, e.rotation);
        t.meshes.Add(r);
    }
}

void Structure(Tables& t, interior::Library& lib) {
    for (const interior::Definition& s : lib.spaces()) {
        auto m = Build(lib, s);
        const interior::Node* holder = m->root.Find("model");
        Row sr{s.name, m->hasModelData ? 1 : 0};
        Put(sr, m->root.scale);
        Put(sr, holder->position);
        Put(sr, holder->scale);
        t.spaces.Add(sr);
        Meshes(t, s.name, -1, m->entries);
        for (const auto& p : m->props) {
            std::string mods;
            for (const auto& mod : p->modules) mods += (mods.empty() ? "" : ",") + mod->className;
            Row r{s.name, p->propID, p->propName, p->hasModel ? 1 : 0};
            Put(r, p->node->position);
            const Quaternionf& q = p->node->rotation;
            r.insert(r.end(), {Cell(q.x), Cell(q.y), Cell(q.z), Cell(q.w)});
            Put(r, p->node->scale);
            r.emplace_back(mods);
            t.props.Add(r);
            Meshes(t, s.name, p->propID, p->entries);
        }
        for (size_t i = 0; i < m->seats.size(); ++i) {
            const interior::InternalSeat& st = *m->seats[i];
            Row r{s.name, static_cast<int>(i), st.prop->propID, st.seatTransformName, st.allowCrewHelmet ? 1 : 0};
            Put(r, st.kerbalEyeOffset);
            Put(r, st.kerbalScale);
            Put(r, st.kerbalOffset);
            r.emplace_back(st.portraitCameraName);
            t.seats.Add(r);
        }
        for (const auto& b : m->buttons)
            t.colliders.Add({s.name, b->owner->prop->propID, b->node->name, (b->onTap || b->onDown) ? 1 : 0, b->onDoubleTap ? 1 : 0,
                             b->onDrag ? 1 : 0});
    }
}

void Seats(Tables& t, interior::Library& lib, const std::vector<std::string>& script) {
    std::unique_ptr<Part> part;
    std::shared_ptr<InternalModel> m;
    std::map<std::string, std::shared_ptr<ProtoCrewMember>> crew;
    std::string id;
    int step = 0;
    const auto member = [&](const std::string& n) {
        auto& c = crew[n];
        if (!c) c = std::make_shared<ProtoCrewMember>(ProtoCrewMember::KerbalType::Crew, n);
        return c;
    };
    const auto dump = [&](const std::string& what) {
        std::string c, seats;
        for (const auto& k : part->protoModuleCrew) c += (c.empty() ? "" : " ") + *k->name() + ":" + std::to_string(k->seatIdx);
        for (const auto* seat : m->seats) seats += (seats.empty() ? "" : " ") + (seat->crew ? *seat->crew->name() : std::string("-")) + (seat->spawned ? "+" : "");
        t.assign.Add({id, step++, what, c, seats});
    };
    for (const std::string& l : script) {
        std::istringstream in(l);
        std::string k;
        in >> k;
        if (k == "case") {
            std::string space;
            in >> id >> space;
            crew.clear();
            step = 0;
            part = std::make_unique<Part>();
            part->fields.CrewCapacity = 3;
            m = Build(lib, *lib.Space(space));
        } else if (k == "crew") {
            std::string n;
            int seat;
            in >> n >> seat;
            member(n)->seatIdx = seat;
            part->protoModuleCrew.push_back(member(n));
        } else if (k == "op" || k == "endcase") {
            if (!part->internalModel) {  // Part.SpawnIVA
                m->Initialize(*part);
                m->SpawnCrew();
                part->internalModel = m;
                dump("spawn");
            }
            if (k == "endcase") continue;
            std::string op, n;
            int idx = 0;
            in >> op >> n >> idx;
            if (op == "remove")
                part->RemoveCrewmember(member(n));
            else if (op == "add")
                part->AddCrewmember(member(n));
            else if (op == "addat")
                part->AddCrewmemberAt(member(n), idx);
            else if (op == "respawn") {
                m->DespawnCrew();
                m->Initialize(*part);
                m->SpawnCrew();
            }
            dump(op + " " + n);
        }
    }
}

struct World {
    CelestialBody body;
    Vessel vessel;
    Part part;
    World() {
        body.atmosphere = true;
        body.atmosphereDepth = 70000.0;
        body.atmosphereUsePressureCurve = false;
        body.atmosphereUseTemperatureCurve = false;
        body.atmospherePressureSeaLevel = 101.325;
        body.atmosphereTemperatureSeaLevel = 288.15;
        body.atmosphereTemperatureLapseRate = 0.0065;
        body.atmosphereGasMassLapseRate = 5.2561;
        body.atmosphereMolarMass = 0.0289644;
        body.position = Vector3d(0.0, -600000.0, 0.0);
        vessel.orbitDriver = std::make_unique<OrbitDriver>();
        vessel.orbitDriver->orbit->referenceBody = &body;
        vessel.loaded = true;
        part.vessel = &vessel;
        part.fields.orgRot = Quaternionf::identity();
        vessel.parts = {&part};
        FlightGlobals::currentMainBody = &body;
        FlightGlobals::ActiveVessel = &vessel;
    }
};

void Apply(World& w, const std::vector<double>& f) {
    Time::deltaTime = static_cast<float>(f[0]);
    Vessel& v = w.vessel;
    v.altitude = f[1];
    v.verticalSpeed = f[2];
    FlightGlobals::ship_heading = static_cast<float>(f[3]);
    FlightInputHandler::state.mainThrottle = static_cast<float>(f[4]);
    FlightInputHandler::state.pitch = static_cast<float>(f[5]);
    FlightInputHandler::state.roll = static_cast<float>(f[6]);
    FlightInputHandler::state.yaw = static_cast<float>(f[7]);
    v.radarAltitude = f[8];
    v.heightFromTerrain = static_cast<float>(f[9]);
    FlightGlobals::SetSpeedMode(static_cast<FlightGlobals::SpeedDisplayModes>(static_cast<int>(f[10]) == 0 ? 0 : static_cast<int>(f[10]) == 1 ? 1 : 2));
    v.obt_velocity = Vector3d(f[11], 0.0, 0.0);
    v.obt_speed = f[11];
    v.srf_velocity = Vector3d(0.0, 0.0, f[12]);
    v.srfSpeed = f[12];
    FlightGlobals::ship_tgtVelocity = Vector3d(0.0, f[13], 0.0);
    FlightGlobals::ship_tgtSpeed = f[13];
    v.geeForce = f[14];
    v.ActionGroups().Set(KSPActionGroup::RCS, f[15] != 0);
    v.ActionGroups().Set(KSPActionGroup::SAS, f[16] != 0);
    v.ActionGroups().Set(KSPActionGroup::Gear, f[17] != 0);
    v.atmDensity = f[18];
}

void Instruments(Tables& t, interior::Library& lib, const std::vector<Frame>& frames, const std::vector<Button>& buttons) {
    for (const interior::Definition& s : lib.spaces()) {
        World w;
        FlightGlobals::SetSpeedMode(FlightGlobals::SpeedDisplayModes::Surface);
        FlightInputHandler::state.mainThrottle = 0.0f;
        auto m = Build(lib, s);
        w.part.fields.CrewCapacity = static_cast<int>(m->seats.size());
        Apply(w, frames.front().v);
        m->Initialize(w.part);
        double now = 0.0;
        for (size_t f = 0; f < frames.size(); ++f) {
            Apply(w, frames[f].v);
            now += 1.0;
            for (const Button& b : buttons) {
                if (b.frame != static_cast<int>(f)) continue;
                for (const auto& btn : m->buttons) {
                    if (btn->node->name != b.target) continue;
                    if (b.kind == "tap") {
                        btn->MouseDown(now);
                        btn->MouseUp(now + 0.05);
                    } else {
                        btn->MouseDown(now);
                        btn->MouseDrag(b.dx, b.dy);
                        btn->MouseUp(now + 0.5);
                    }
                    btn->Tick(now + 0.9);
                }
            }
            m->OnUpdate(true);
            t.state.Add({s.name, static_cast<int>(f), FlightInputHandler::state.mainThrottle,
                         static_cast<int>(FlightGlobals::speedDisplayMode())});
            for (const auto& p : m->props)
                for (const auto& mod : p->modules) {
                    if (mod->className == "InternalNavBall") continue;  // table nav
                    for (const interior::Output& o : mod->outputs) {
                        const int kind = static_cast<int>(o.kind);
                        Row r{s.name, static_cast<int>(f), p->propID, kind, o.target, o.base, o.value};
                        if (o.kind == interior::OutputKind::RotateFromInitial || o.kind == interior::OutputKind::LocalRotation) {
                            PutQ(r, Quaternionf(o.v[0], o.v[1], o.v[2], o.v[3]));
                            t.hands.Add(r);
                        } else {
                            r.insert(r.end(), {Cell(o.v[0]), Cell(o.v[1]), Cell(o.v[2]), Cell(o.v[3]), Cell(o.active ? 1 : 0), Cell(o.text)});
                            t.outputs.Add(r);
                        }
                    }
                }
        }
        FlightGlobals::ActiveVessel = nullptr;
        FlightGlobals::currentMainBody = nullptr;
        w.vessel.parts.clear();
    }
}

// the nav ball's markers against a live orbit: the inputs core read are written next to its outputs
void NavBall(Tables& t, interior::Library& lib) {
    World w;
    auto m = Build(lib, *lib.Space("mk1pod_IVA"));
    m->Initialize(w.part);
    w.body.gravParameter = 3.5316e12;
    w.body.Radius = 600000.0;
    const Quaternionf orientations[] = {Quaternionf::identity(), UnityNative::Euler(Vector3f(10.0f, 200.0f, -30.0f)),
                                        UnityNative::Euler(Vector3f(-75.0f, 45.0f, 120.0f))};
    const Vector3d vels[] = {Vector3d(2200.0, 30.0, -10.0), Vector3d(-5.0, 180.0, 900.0), Vector3d(0.05, 0.0, 0.0)};
    const Vector3f coms[] = {Vector3f(0.0f, 0.0f, 0.0f), Vector3f(120.0f, 40.0f, -7.0f), Vector3f(-3.0f, 2.0f, 1.0f)};
    int k = 0;
    for (const Quaternionf& q : orientations)
        for (int j = 0; j < 3; ++j) {
            FlightGlobals::ship_orientation = q;
            FlightGlobals::ship_orientation_offset = UnityNative::Inverse(q);
            const int mode = (k + j) % 3;
            FlightGlobals::SetSpeedMode(static_cast<FlightGlobals::SpeedDisplayModes>(mode));
            w.vessel.obt_velocity = vels[j];
            w.vessel.srf_velocity = vels[(j + 1) % 3];
            FlightGlobals::ship_tgtVelocity = vels[(j + 2) % 3];
            w.vessel.CoM = coms[j];
            w.vessel.orbitDriver->orbit->UpdateFromStateVectors(Vector3d(700000.0, 0.0, 1000.0), Vector3d(10.0, 0.0, 2200.0), &w.body, 0.0);
            m->OnUpdate(true);
            for (const auto& p : m->props)
                for (const auto& mod : p->modules) {
                    if (mod->className != "InternalNavBall") continue;
                    for (const interior::Output& o : mod->outputs) {
                        Row r{k, static_cast<int>(o.kind), o.target, o.active ? 1 : 0};
                        PutQ(r, o.kind == interior::OutputKind::Active ? Quaternionf::identity() : Quaternionf(o.v[0], o.v[1], o.v[2], o.v[3]));
                        t.nav.Add(r);
                    }
                }
            ++k;
        }
    FlightGlobals::ActiveVessel = nullptr;
    FlightGlobals::currentMainBody = nullptr;
    w.vessel.parts.clear();
}

void Camera(Tables& t, interior::InteriorSystem& sys, const std::vector<std::vector<double>>& script) {
    Device device;
    GameSettings::SetDefaultValues();
    InputEnvironment::device = &device;
    GameSettings::IVA_RETAIN_CONTROL_POINT = true;
    for (int female = 0; female < 2; ++female) {
        World w;
        CameraManager manager;
        manager.Awake();
        auto crew = std::make_shared<ProtoCrewMember>(ProtoCrewMember::KerbalType::Crew, female ? "Fem" : "Jeb");
        crew->set_gender(female ? ProtoCrewMember::Gender::Female : ProtoCrewMember::Gender::Male);
        w.part.fields.CrewCapacity = 3;
        w.part.fields.orgPos = Vector3f(0.5f, 2.0f, -0.25f);
        w.part.fields.orgRot = UnityNative::Euler(Vector3f(0.0f, 30.0f, 0.0f));
        w.part.protoModuleCrew = {crew};
        auto m = Build(sys.library, *sys.library.Space("mk1pod_IVA"));
        m->Initialize(w.part);
        m->SpawnCrew();
        w.part.internalModel = m;
        w.vessel.CrewListSetDirty();
        sys.Request();
        sys.eyeInitialPos = Vector3f(0.01f, 0.25f, 0.05f);
        sys.camera = interior::InternalCamera();  // a flight scene of its own
        sys.camera.Start();
        const bool ok = sys.SetCameraIVA();
        Row ci{female, ok ? 1 : 0};
        Put(ci, m->root.position);
        Put(ci, m->seats[0]->seatTransform->position);
        PutQ(ci, m->root.rotation);
        t.camin.Add(ci);
        for (size_t i = 0; i < script.size(); ++i) {
            device.cam = script[i];
            Time::deltaTime = static_cast<float>(script[i][0]);
            sys.camera.Update(static_cast<float>(i));
            interior::Pose p;
            sys.CameraPose(p);
            Row r{female, static_cast<int>(i), sys.camera.currentPitch, sys.camera.currentRot, sys.camera.currentZoom, sys.camera.currentFoV};
            r.insert(r.end(), {Cell(static_cast<double>(p.position.x)), Cell(static_cast<double>(p.position.y)), Cell(static_cast<double>(p.position.z))});
            PutQ(r, p.rotation);
            t.camera.Add(r);
        }
        CameraMouseLook::SetMouseLook(false);
        sys.camera.enabled = false;
        w.part.internalModel.reset();
        w.vessel.parts.clear();
        FlightGlobals::ActiveVessel = nullptr;
        manager.OnDestroy();
    }
    InputEnvironment::device = nullptr;
}

}  // namespace

int RunWp34aInterior(const RunnerOptions& opt) {
    GameData data;
    GameData::Options o;
    o.gameRoot = ksp::testing::GameRoot();
    data.Load(o);
    PhysicsGlobals pg;
    PhysicsGlobals* savedPg = PhysicsGlobals::Instance();
    PhysicsGlobals::SetInstance(&pg);
    Tables t;

    std::vector<Frame> frames;
    std::vector<Button> buttons;
    std::vector<std::vector<double>> camera;
    std::vector<std::string> seats;
    std::ifstream in(opt.harness + "/../core/tests/data/wp34a_scenario.txt");
    for (std::string l; std::getline(in, l);) {
        std::istringstream s(l);
        std::string k;
        s >> k;
        if (k == "frame" || k == "camera") {
            std::vector<double> v;
            for (double d; s >> d;) v.push_back(d);
            if (k == "frame")
                frames.push_back({v});
            else
                camera.push_back(v);
        } else if (k == "button") {
            Button b;
            s >> b.frame >> b.kind >> b.space >> b.target >> b.dx >> b.dy;
            buttons.push_back(b);
        } else if (!k.empty()) {
            seats.push_back(l);
        }
    }

    if (frames.empty() || camera.empty()) return 2;

    interior::InteriorSystem sys;
    sys.library.Compile(data.database);
    t.counts.Add({"spaces", static_cast<int>(sys.library.spaces().size())});
    t.counts.Add({"props", static_cast<int>(sys.library.props().size())});
    for (const auto& ap : data.parts.loadedParts) {
        if (!ap->internalConfig || !ap->internalConfig->HasData()) continue;
        const std::string* name = ap->internalConfig->GetValuePtr("name");
        const interior::Definition* d = name != nullptr ? sys.library.Space(*name) : nullptr;
        const int crew = ap->partPrefab != nullptr ? ap->partPrefab->fields.CrewCapacity : -1;
        const int n = d != nullptr ? static_cast<int>(Build(sys.library, *d)->seats.size()) : -1;
        t.parts.Add({ap->name, name ? *name : std::string(), crew, n});
    }
    Structure(t, sys.library);
    Seats(t, sys.library, seats);
    Instruments(t, sys.library, frames, buttons);
    NavBall(t, sys.library);
    Camera(t, sys, camera);
    PhysicsGlobals::SetInstance(savedPg);

    golden::File g;
    g.dataset = "wp34a_interior";
    g.description = "cockpit interiors (WP-34a)";
    g.tables = {t.counts, t.parts,  t.spaces,  t.meshes, t.props, t.seats, t.colliders,
                t.assign, t.state,  t.outputs, t.hands,  t.nav,   t.camin, t.camera};
    return WriteCandidate(opt, g, "wp34a_interior/wp34a_interior.json");
}

KSP_GOLDEN_DATASET("wp34a_interior", 900, RunWp34aInterior);
