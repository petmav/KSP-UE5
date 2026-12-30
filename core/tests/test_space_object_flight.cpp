// WP-09b: an asteroid that comes to life in the hosted flight: a claw grabs it, a drill gets ore from it, and the loaded save holds the
// same body; a released craft that drifts into it is stopped by its colliders. The prefab data is the game's (testdata/space_objects/prefabs.cfg). The claw and the drill get SYNTHETIC models (written here,
// no game data: a box arm with the cap at its tip, and a body with an ImpactTransform), since the mirror's .mu files are empty.
// The craft is flown to the asteroid with FlightGlobals.SetShipOrbitRendezvous (the debug menu's own move).
#include <doctest/doctest.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "game_root.hpp"
#include "test_scratch.hpp"
#include "ksp/celestial/flight_globals.hpp"
#include "ksp/core/cheat_options.hpp"
#include "ksp/modules/space_object_prefabs.hpp"
#include "ksp/orbit/orbit.hpp"
#include "ksp/unity/random.hpp"
#include "ksp/vessel/discovery_info.hpp"
#include "ksp/util/simplex.hpp"
#include "ksp/vessel/vessel.hpp"
#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_debug.h"
#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_game.h"
#include "kspcore/kspcore_space.h"

namespace fs = std::filesystem;
using namespace ksp;

namespace {

// ---- synthetic .mu models (PartReader.cs:205 and on, as tests/capi/capi_mu_writer.h) ------------------------------------------------

struct Mu {
    std::ofstream f;
    explicit Mu(const fs::path& path) : f(path, std::ios::binary) {}
    void I(int32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); }
    void F(float v) { f.write(reinterpret_cast<const char*>(&v), 4); }
    void B(bool v) { f.put(v ? 1 : 0); }
    void S(const std::string& s) {
        f.put(static_cast<char>(s.size()));
        f.write(s.data(), static_cast<std::streamsize>(s.size()));
    }
    void V(float x, float y, float z) { F(x), F(y), F(z); }
    void Node(const std::string& name, float x, float y, float z, float qx = 0.0f, float qw = 1.0f) {
        S(name);
        V(x, y, z);
        F(qx), F(0), F(0), F(qw);
        V(1, 1, 1);
    }
    void Box(float sx, float sy, float sz, float x, float y, float z) { I(28), B(false), V(sx, sy, sz), V(x, y, z); }
    void ChildBegin() { I(0); }
    void ChildEnd() { I(1); }
    void Begin(const std::string& root) {
        I(76543), I(5), S("kspcore space object test");
        Node(root, 0, 0, 0);
    }
    void Curve(const std::string& path, const std::string& property, float at0, float at1) {  // PartReader.cs:830, one second
        const float slope = at1 - at0;
        S(path), S(property);
        I(0), I(8), I(8), I(2);
        F(0), F(at0), F(slope), F(slope), I(0);
        F(1), F(at1), F(slope), F(slope), I(0);
    }
};

constexpr float kUp = 0.70710678118654752f;  // a transform whose z axis is the part's y axis: -90 degrees about x

void WriteModels(const fs::path& dir) {
    fs::create_directories(dir);
    {
        Mu m(dir / "claw.mu");
        m.Begin("claw");
        m.I(2), m.I(1), m.S("Deploy");  // Animation: one clip, three curves
        for (int i = 0; i < 6; ++i) m.F(0);
        m.I(0), m.I(3);
        m.Curve("arm", "m_LocalPosition.x", 0, 0);
        m.Curve("arm", "m_LocalPosition.y", 0, 1);
        m.Curve("arm", "m_LocalPosition.z", 0, 0);
        m.S(""), m.B(false);
        m.ChildBegin();
        m.Node("arm", 0, 0, 0);
        m.Box(0.8f, 1.0f, 0.8f, 0, 0.5f, 0);
        m.ChildBegin();
        m.Node("ArticulatedCap", 0, 1.0f, 0, -kUp, kUp);
        m.ChildEnd();
        m.ChildEnd();
    }
    {
        Mu m(dir / "drill.mu");
        m.Begin("drill");
        m.I(2), m.I(1), m.S("Drill_Deploy");  // the clip RadialDrill.cfg's ModuleAnimationGroup plays
        for (int i = 0; i < 6; ++i) m.F(0);
        m.I(0), m.I(1);
        m.Curve("ImpactTransform", "m_LocalPosition.y", 0, 0);
        m.S(""), m.B(false);
        m.Box(0.2f, 0.2f, 0.2f, 0, 0, 0);
        m.ChildBegin();
        m.Node("ImpactTransform", -0.5f, 0, 0, -kUp, kUp);
        m.ChildEnd();
    }
    std::ofstream ref(dir / "mucollider_reference.json", std::ios::binary);
    ref << "{\"parts\": {\n"
           "\"GrapplingDevice\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Utility/GrapplingDevice/GrapplingArm.mu\"}, \"reduced\": {\"file\": \"claw.mu\"}},\n"
           "\"RadialDrill\": {\"mu\": {\"origin\": \"GameData/Squad/Parts/Resources/RadialDrill/TriBitDrill.mu\"}, \"reduced\": {\"file\": \"drill.mu\"}}}}\n";
}

// ---- the craft: a probe core, the claw (arm out) on it, a drill on its side and an empty ore tank under it --------------------------

constexpr float kCoreHalf = 0.1870818f, kClawBase = 0.1126614f, kTankHalf = 0.9f;

void WritePart(std::ofstream& f, const std::string& id, float x, float y, const std::string& rest) {
    f << "PART\n{\n\tpart = " << id << "\n\tpartName = Part\n\tpos = " << x << "," << y << ",0\n\tattPos = 0,0,0\n\tattPos0 = " << x << "," << y
      << ",0\n\trot = 0,0,0,1\n\tattRot = 0,0,0,1\n\tattRot0 = 0,0,0,1\n\tmir = 1,1,1\n\tsymMethod = Radial\n\tistg = -1\n\tdstg = 0\n"
         "\tsidx = 0\n\tsqor = -1\n\tsepI = 0\n\tattm = 0\n\tmodCost = 0\n\tmodMass = 0\n\tmodSize = 0,0,0\n"
      << rest << "}\n";
}

void WriteCraft(const fs::path& path) {
    std::ofstream f(path, std::ios::binary);
    f << "ship = Prospector\nversion = 1.12.5\ndescription = \ntype = VAB\nsize = 2,3,2\n";
    WritePart(f, "probeCoreOcto.v2_100", 0, 0,
              "\tlink = GrapplingDevice_101\n\tlink = RadialDrill_102\n\tlink = SmallTank_103\n\tattN = top,GrapplingDevice_101_0|0.1870818|0\n"
              "\tattN = bottom,SmallTank_103_0|-0.1870818|0\n");
    WritePart(f, "GrapplingDevice_101", 0, kCoreHalf + kClawBase,
              "\tattN = top,probeCoreOcto.v2_100_0|-0.1126614|0\n\tMODULE\n\t{\n\t\tname = ModuleGrappleNode\n\t}\n"
              "\tMODULE\n\t{\n\t\tname = ModuleAnimateGeneric\n\t\taniState = LOCKED\n\t\tanimSwitch = False\n\t\tanimTime = 1\n\t\tanimSpeed = 1\n\t}\n");
    WritePart(f, "RadialDrill_102", -0.45f, 0, "\tsrfN = srfAttach,probeCoreOcto.v2_100\n");
    WritePart(f, "SmallTank_103", 0, -(kCoreHalf + kTankHalf),
              "\tattN = top,probeCoreOcto.v2_100_0|0.9|0\n"
              "\tRESOURCE\n\t{\n\t\tname = Ore\n\t\tamount = 0\n\t\tmaxAmount = 300\n\t\tflowState = True\n\t}\n");
}

// ---- the hosted game --------------------------------------------------------------------------------------------------------------

struct Guard {
    std::array<int, 256> table = Simplex::StaticPermutation();
    UnityRandom::State state = UnityRandom::Global().state();
    ~Guard() {
        Simplex::StaticPermutation() = table;
        UnityRandom::Global().SetState(state);
        CheatOptions::InfiniteElectricity = false;
        SetSpaceObjectPrefabRoot("");
    }
};

struct Hosted09b {
    bool available = false;
    fs::path root = kspcore_tests::ProcessScratch() / "wp09b";
    kspcore_sim* sim = nullptr;

    Hosted09b() {
        if (!fs::exists(fs::path(ksp::testing::GameRoot()) / "GameData" / "Squad")) return;
        fs::create_directories(root / "saves");
        fs::create_directories(root / "extraction" / "space_objects");
        fs::copy_file(fs::path(KSPCORE_PROJECT_ROOT) / "core" / "testdata" / "space_objects" / "prefabs.cfg",
                      root / "extraction" / "space_objects" / "prefabs.cfg", fs::copy_options::overwrite_existing);
        WriteModels(root / "model");
        WriteCraft(root / "prospector.craft");
        static const std::string gameRoot = ksp::testing::GameRoot(), dataDir = KSPCORE_DATA_DIR;
        const std::string reduced = (root / "model").generic_string(), saves = (root / "saves").generic_string(),
                          extraction = (root / "extraction").generic_string();
        kspcore_game_config cfg{};
        cfg.struct_size = sizeof cfg;
        cfg.guid_seed = 909u;
        cfg.game_root = gameRoot.c_str();
        cfg.data_dir = dataDir.c_str();
        cfg.reduced_model_dir = reduced.c_str();
        cfg.saves_dir = saves.c_str();
        cfg.extraction_root = extraction.c_str();
        REQUIRE(kspcore_game_init(&cfg) == 1);
        REQUIRE(kspcore_game_load_database(nullptr, nullptr) == 1);
        sim = kspcore_sim_create();
        REQUIRE(sim != nullptr);
        available = true;
    }
    ~Hosted09b() {
        if (sim != nullptr) kspcore_sim_destroy(sim);
        if (available) kspcore_game_shutdown();
    }
    void Frames(int n) {
        for (int i = 0; i < n; ++i) REQUIRE(kspcore_frame(sim, 0.02) == 1);
    }
    void Loaded(int scene) {
        Frames(1);
        REQUIRE(kspcore_scene_loaded(sim, scene) == 1);
        Frames(3);
    }
    void PartEvent(uint32_t part, const char* name) {
        kspcore_command c{};
        c.struct_size = sizeof c;
        c.kind = KSPCORE_CMD_PART_EVENT;
        c.i0 = static_cast<int32_t>(part);
        c.text = name;
        REQUIRE(kspcore_commands_submit(sim, &c, 1) == 1);
        Frames(1);
    }
    // the snapshot's first loaded part of that model; 0: none
    uint32_t Part(const char* model, int32_t* vessel = nullptr) {
        const kspcore_snapshot_view* s = kspcore_snapshot(sim);
        for (uint32_t i = 0; i < s->part_count; ++i)
            if (std::strcmp(kspcore_game_model_name(s->parts[i].model_id), model) == 0) {
                if (vessel != nullptr) *vessel = s->parts[i].vessel_id;
                return s->parts[i].id;
            }
        return 0;
    }
    const kspcore_part_state* PartState(uint32_t id) {
        const kspcore_snapshot_view* s = kspcore_snapshot(sim);
        for (uint32_t i = 0; i < s->part_count; ++i)
            if (s->parts[i].id == id) return &s->parts[i];
        return nullptr;
    }
    double Amount(uint32_t part, const char* resource) {
        kspcore_part_resource rows[8];
        const size_t n = kspcore_part_resources(sim, part, rows, 8);
        for (size_t i = 0; i < n && i < 8; ++i)
            if (std::strcmp(rows[i].name, resource) == 0) return rows[i].amount;
        return -1.0;
    }
};

Vector3d Rotate(const float q[4], const Vector3d& v) {
    const Vector3d u(q[0], q[1], q[2]);
    const Vector3d t = Vector3d::Cross(u, v) * 2.0;
    return v + t * static_cast<double>(q[3]) + Vector3d::Cross(u, t);
}

// distance along `dir` from `from` to the first triangle of the object's mesh (Moller-Trumbore), in the mesh's space; < 0: none
double RayMesh(const kspcore_space_object_mesh& m, const Vector3d& from, const Vector3d& dir) {
    double best = -1.0;
    for (uint32_t t = 0; t < m.triangle_count; ++t) {
        Vector3d p[3];
        for (int k = 0; k < 3; ++k) {
            const float* v = m.positions + 3 * m.indices[3 * t + static_cast<uint32_t>(k)];
            p[k] = Vector3d(v[0], v[1], v[2]);
        }
        const Vector3d e1 = p[1] - p[0], e2 = p[2] - p[0], h = Vector3d::Cross(dir, e2);
        const double det = Vector3d::Dot(e1, h);
        if (std::abs(det) < 1e-12) continue;
        const Vector3d s = from - p[0], q = Vector3d::Cross(s, e1);
        const double a = Vector3d::Dot(s, h) / det, b = Vector3d::Dot(dir, q) / det, d = Vector3d::Dot(e2, q) / det;
        if (a >= 0.0 && b >= 0.0 && a + b <= 1.0 && d > 0.0 && (best < 0.0 || d < best)) best = d;
    }
    return best;
}

// the active vessel's centre of mass at the target's plus `offset` (world axes), with the velocity `velocity` relative to it: the debug
// console's /rendezvous (FlightGlobals.SetShipOrbitRendezvous)
void Rendezvous(kspcore_sim* sim, Vessel* target, const Vector3d& offset, const Vector3d& velocity) {
    const Orbit* o = target->GetCurrentOrbit();
    const Vector3d v = o->vel.normalized(), n = o->GetOrbitNormal(), x = Vector3d::Cross(v, n);
    const auto in = [&](const Vector3d& world) {
        const Vector3d w = world.xzy();
        return Vector3d(Vector3d::Dot(w, x), Vector3d::Dot(w, v), Vector3d::Dot(w, n));
    };
    const Vector3d p = in(offset), s = in(velocity);
    size_t index = 0;
    while (index < FlightGlobals::Vessels.size() && FlightGlobals::Vessels[index] != target) ++index;
    REQUIRE(index < FlightGlobals::Vessels.size());
    char line[256];
    std::snprintf(line, sizeof line, "/rendezvous %zu %.17g %.17g %.17g %.17g %.17g %.17g", index, p.x, p.y, p.z, s.x, s.y, s.z);
    const char* text = nullptr;
    const int status = kspcore_console_execute(sim, line, &text);
    INFO(line << " -> " << (text != nullptr ? text : ""));
    REQUIRE(status == KSPCORE_CONSOLE_OK);
}

}  // namespace

TEST_CASE("WP-09b a claw holds an asteroid, a drill gets ore from it, the loaded save holds the same body, and it stops a craft") {
    Guard guard;
    Hosted09b g;
    if (!g.available) return;
    REQUIRE(kspcore_game_new(g.sim, KSPCORE_MODE_SANDBOX, "wp09b") == 1);
    g.Loaded(KSPCORE_SCENE_SPACECENTER);
    REQUIRE(kspcore_game_launch_craft(g.sim, (g.root / "prospector.craft").generic_string().c_str(), "LaunchPad") == 1);
    g.Loaded(KSPCORE_SCENE_FLIGHT);
    g.Frames(50);
    CheatOptions::InfiniteElectricity = true;

    Vessel* craft = FlightGlobals::ActiveVessel;
    REQUIRE(craft != nullptr);
    const auto asteroid = [] {
        Vessel* out = nullptr;
        for (Vessel* v : FlightGlobals::Vessels)
            if (v != nullptr && v->vesselType == VesselType::SpaceObject && v->comet != nullptr && out == nullptr) out = v;
        for (Vessel* v : FlightGlobals::Vessels)
            if (v != nullptr && v->vesselType == VesselType::SpaceObject && v->vesselName.rfind("Ast.", 0) == 0) return v;
        return out;
    };
    for (int i = 0; i < 2000 && asteroid() == nullptr; ++i) g.Frames(1);
    Vessel* rock = asteroid();
    REQUIRE(rock != nullptr);
    REQUIRE(rock->vesselName.rfind("Ast.", 0) == 0);

    // far enough from the largest class, close enough to load
    Rendezvous(g.sim, rock, Vector3d(0.0, -150.0, 0.0), Vector3d());
    for (int i = 0; i < 1500 && (rock->packed || craft->packed); ++i) g.Frames(1);
    MESSAGE("loaded " << rock->loaded << " packed " << rock->packed << " craft packed " << craft->packed << " distance " << (Vector3d(rock->CoMD) - Vector3d(craft->CoMD)).magnitude() << " part " << g.Part("PotatoRoid") << " situation " << static_cast<int>(rock->situation) << " size " << static_cast<int>(rock->GetDiscoveryInfo().objectSize()));
    REQUIRE(rock->loaded);
    REQUIRE_FALSE(rock->packed);
    REQUIRE_FALSE(craft->packed);
    g.Frames(20);

    uint32_t rockPart = g.Part("PotatoRoid");
    REQUIRE(rockPart != 0);
    kspcore_space_object_mesh mesh{};
    REQUIRE(kspcore_space_object_mesh_get(g.sim, rockPart, &mesh) == 1);
    CHECK(mesh.comet == 0);
    CHECK(mesh.vertex_count >= 162);
    CHECK(mesh.collider_count >= 1);
    CHECK(std::string(mesh.material).rfind("ProceduralAsteroid", 0) == 0);
    CHECK(mesh.texture_count >= 1);
    kspcore_space_object_collider solid{};
    REQUIRE(kspcore_space_object_collider_get(g.sim, rockPart, 0, &solid) == 1);
    CHECK(solid.vertex_count >= 4);
    CHECK(kspcore_space_object_collider_get(g.sim, rockPart, mesh.collider_count, &solid) == 0);
    kspcore_space_object_texture texture{};
    CHECK(kspcore_space_object_texture_get(g.sim, rockPart, 0, &texture) == 1);
    // the colliders the physics world has are the body's
    CHECK(kspcore_part_collider_proxies(g.sim, rockPart, nullptr, 0) == mesh.collider_count);
    const uint32_t seed = static_cast<uint32_t>(mesh.seed), vertices = mesh.vertex_count;
    const std::vector<float> shape(mesh.positions, mesh.positions + 3 * mesh.vertex_count);
    const float volume = mesh.volume;
    CHECK(rock->totalMass == doctest::Approx(volume * 0.03).epsilon(1e-4));

    // under the rock along the claw's own axis (the craft's up), the cap 0.6 m short of the surface, then closing at 0.4 m/s
    const uint32_t core = g.Part("probeCoreOcto.v2"), claw = g.Part("GrapplingDevice"), drill = g.Part("RadialDrill"), tank = g.Part("SmallTank");
    REQUIRE(core != 0);
    REQUIRE(claw != 0);
    REQUIRE(drill != 0);
    REQUIRE(tank != 0);
    const kspcore_part_state* c = g.PartState(claw);
    const kspcore_part_state* r = g.PartState(rockPart);
    const Vector3d up = Rotate(c->rotation, Vector3d(0, 1, 0));
    const Vector3d cap = Vector3d(c->position[0], c->position[1], c->position[2]) + up * 2.5;
    const float inverse[4] = {-r->rotation[0], -r->rotation[1], -r->rotation[2], r->rotation[3]};
    const Vector3d centre(r->position[0], r->position[1], r->position[2]);
    const Vector3d offset = Vector3d(craft->CoMD) - Vector3d(rock->CoMD);
    // the craft's cap on the line through the rock's centre
    const Vector3d lateral = (centre - cap) - up * Vector3d::Dot(centre - cap, up);
    // the surface on that line, from a point 300 m short of the centre (outside every class)
    const double hit = RayMesh(mesh, Rotate(inverse, up * -300.0), Rotate(inverse, up));
    REQUIRE(hit > 0.0);
    const double gap = Vector3d::Dot(centre - cap, up) - (300.0 - hit);
    Rendezvous(g.sim, rock, offset + lateral + up * (gap - 0.6), up * 0.4);

    const auto joined = [&] {
        int32_t a = 0, b = 0;
        g.Part("PotatoRoid", &a);
        g.Part("GrapplingDevice", &b);
        return a != 0 && a == b;
    };
    for (int i = 0; i < 1500 && !joined(); ++i) g.Frames(1);
    REQUIRE(joined());
    craft = FlightGlobals::ActiveVessel;
    g.Frames(50);
    CHECK(joined());

    // the drill
    REQUIRE(g.Amount(tank, "Ore") == 0.0);
    const double rockMass = [&] { return static_cast<double>(craft->totalMass); }();
    g.PartEvent(drill, "DeployModule");
    g.Frames(200);
    g.PartEvent(drill, "StartResourceConverter");
    g.Frames(500);
    const double ore = g.Amount(tank, "Ore");
    CHECK(ore > 0.0);
    MESSAGE("ore after 10 s: " << ore << ", rock and craft " << rockMass << " t -> " << craft->totalMass << " t");

    // the same body after a save and a load
    REQUIRE(kspcore_game_save(g.sim, "wp09b", "held") == 1);
    REQUIRE(kspcore_game_exit_to_main_menu(g.sim) == 1);
    g.Loaded(KSPCORE_SCENE_MAINMENU);
    // a flight's save is written for the space centre; the "Fly" button takes the craft up again
    REQUIRE(kspcore_game_fly_vessel(g.sim, "wp09b", "held", -1) == 1);
    g.Loaded(KSPCORE_SCENE_FLIGHT);
    for (int i = 0; i < 500 && (FlightGlobals::ActiveVessel == nullptr || FlightGlobals::ActiveVessel->packed); ++i) g.Frames(1);
    g.Frames(20);
    rockPart = g.Part("PotatoRoid");
    REQUIRE(rockPart != 0);
    kspcore_space_object_mesh again{};
    REQUIRE(kspcore_space_object_mesh_get(g.sim, rockPart, &again) == 1);
    CHECK(static_cast<uint32_t>(again.seed) == seed);
    CHECK(again.volume == volume);
    REQUIRE(again.vertex_count == vertices);
    CHECK(std::memcmp(again.positions, shape.data(), shape.size() * sizeof(float)) == 0);
    CHECK(joined());

    // a craft rests against it: let go, then come at the rock from the other side with the tank end first; the colliders stop the craft
    // (the claw's own event: the drill has drained the probe core, so the part window's Release is locked)
    PartModule* grapple = nullptr;
    for (Part* p : FlightGlobals::ActiveVessel->parts)
        if (PartModule* m = p->FindModuleOfClass("ModuleGrappleNode")) grapple = m;
    REQUIRE(grapple != nullptr);
    grapple->Events()["Release"]->Invoke();
    g.Frames(100);
    craft = FlightGlobals::ActiveVessel;
    rock = nullptr;
    for (Vessel* v : FlightGlobals::Vessels)
        if (v != craft && v->loaded && v->parts.size() == 1) rock = v;
    REQUIRE(rock != nullptr);
    rockPart = g.Part("PotatoRoid");
    REQUIRE(kspcore_space_object_mesh_get(g.sim, rockPart, &again) == 1);
    const kspcore_part_state* body = g.PartState(rockPart);
    const Vector3d axis = Rotate(g.PartState(g.Part("probeCoreOcto.v2"))->rotation, Vector3d(0, 1, 0));
    const float back[4] = {-body->rotation[0], -body->rotation[1], -body->rotation[2], body->rotation[3]};
    const double out = 300.0 - RayMesh(again, Rotate(back, axis * 300.0), Rotate(back, axis * -1.0));
    REQUIRE(out > 0.0);
    REQUIRE(out < 100.0);
    Rendezvous(g.sim, rock, axis * (out + 2.5), axis * -0.5);
    g.Frames(1);
    const auto closing = [&] { return Vector3d::Dot(craft->obt_velocity - rock->obt_velocity, axis); };
    CHECK(closing() < -0.4);
    double lowest = 1e9;
    for (int i = 0; i < 600; ++i) {  // 12 s: 6 m of travel without a collider
        g.Frames(1);
        const Vector3d m(rock->CoMD);
        if (!craft->packed && !rock->packed) lowest = std::min(lowest, Vector3d::Dot(Vector3d(craft->CoMD) - m, axis) - out);
    }
    MESSAGE("closest the craft's centre of mass came to the surface under it: " << lowest << " m; closing speed now " << closing());
    CHECK(lowest > 0.0);
    CHECK(lowest < 1.0);       // it did touch
    CHECK(closing() > -0.25);  // an off-centre contact: part of the 0.5 m/s goes into the craft's spin
    CHECK(craft->parts.size() == 4);
}
