// WP-40c gate: CompoundPart's editor flow (CompoundPart.cs) and CModuleLinkedMesh against tools/wp40/compound_reference.py (written from the C#).
// The parts are stock strutConnector / fuelTank prefabs; the strut's named model transforms and the physics query results are SYNTHETIC fixtures
// (the strut and fuel line .mu files are not in the repository).
#include <cstring>
#include <fstream>
#include <map>
#include <set>

#include "ksp/events/game_events.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/modules/module_linked_mesh.hpp"
#include "nlohmann/json.hpp"
#include "resource_fixture.hpp"
#include "test_hygiene.hpp"

using namespace ksp;
using namespace ksp::rtest;
using json = nlohmann::json;

namespace {

float Flt(const json& h) {
    const uint32_t u = static_cast<uint32_t>(std::stoul(h.get<std::string>(), nullptr, 16));
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
Vector3f Vec(const json& j) { return Vector3f(Flt(j[0]), Flt(j[1]), Flt(j[2])); }
Quaternionf Quat(const json& j) { return Quaternionf(Flt(j[0]), Flt(j[1]), Flt(j[2]), Flt(j[3])); }
std::string Hex(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    char b[16];
    std::snprintf(b, sizeof b, "%08x", u);
    return b;
}
json HexV(const Vector3f& v) { return json::array({Hex(v.x), Hex(v.y), Hex(v.z)}); }
json HexQ(const Quaternionf& q) { return json::array({Hex(q.x), Hex(q.y), Hex(q.z), Hex(q.w)}); }
std::string Words(const Vector3f& v) { return Hex(v.x) + " " + Hex(v.y) + " " + Hex(v.z); }

struct Hit {
    int part;
    Vector3f point, normal;
    float distance;
};

struct CompoundScene {
    std::vector<std::unique_ptr<Part>> parts;       // targets first, then the struts
    std::vector<CompoundPart*> struts;
    std::vector<CModuleLinkedMesh*> meshes;
    std::vector<std::function<void()>> delayed;
    std::vector<std::optional<Hit>> rays;
    std::vector<Hit> mouseHits;
    std::set<const Part*> frozen;
    std::vector<std::string> log;
    bool up = false, del = false, selected = false, mirror = false;
    Vector3f mouse{};
    int current = 0;
    size_t targets = 0;

    CompoundRayHit Make(const Hit& h) {
        CompoundRayHit r;
        r.part = h.part < 0 ? nullptr : parts[static_cast<size_t>(h.part)].get();
        r.point = h.point;
        r.normal = h.normal;
        r.distance = h.distance;
        return r;
    }
    int IndexOf(const Part* p) const {
        for (size_t i = 0; i < parts.size(); i++)
            if (parts[i].get() == p) return static_cast<int>(i);
        return -1;
    }
};

Hit ReadHit(const json& j) { return Hit{j["part"].get<int>(), Vec(j["point"]), Vec(j["normal"]), Flt(j["distance"])}; }

LinkedMeshRig ReadRig(const json& rig, bool endcap) {
    LinkedMeshRig r;
    auto object = [&](const char* name, LinkedMeshRig::Object& o) {
        o.present = true;
        o.pose.position = Vec(rig[name][0]);
        o.pose.rotation = Quat(rig[name][1]);
    };
    object("line", r.line);
    object("targetAnchor", r.targetAnchor);
    object("startCap", r.startCap);
    object("targetCollider", r.targetCollider);
    if (endcap) object("endCap", r.endCap);
    r.anchorParent.position = Vec(rig["anchorParent"][0]);
    r.anchorParent.rotation = Quat(rig["anchorParent"][1]);
    return r;
}

json State(CompoundScene& s, size_t i) {
    CompoundPart& c = *s.struts[i];
    CModuleLinkedMesh& m = *s.meshes[i];
    const LinkedMeshRig& r = m.Rig();
    PartTransform& ref = c.GetReferenceTransform();
    json v = json::array({HexV(c.compoundFields.direction), HexV(c.compoundFields.targetPosition), HexQ(c.compoundFields.targetRotation), HexV(c.wTgtPos()),
                          HexQ(c.wTgtRot()), HexV(m.TargetAnchorWorld().position), HexQ(m.TargetAnchorWorld().rotation), HexQ(m.LineRotation()),
                          HexQ(r.startCap.pose.rotation), HexQ(r.endCap.pose.rotation), HexV(ref.position), HexQ(ref.rotation),
                          HexV(c.partTransform.position), HexQ(c.partTransform.rotation), Hex(m.LineScaleZ())});
    return json{{"attach", static_cast<int>(c.attachState())},
                {"target", c.target == nullptr ? -1 : s.IndexOf(c.target)},
                {"ids", json::array({c.tgtId(), c.targetPersistentId()})},
                {"tweaking", c.isTweakingTarget()},
                {"tweakStarted", c.tweakStarted()},
                {"active", json::array({r.line.active, r.targetAnchor.active, r.startCap.active, r.endCap.present ? r.endCap.active : true,
                                        r.targetCollider.active})},
                {"v", v}};
}

}  // namespace

TEST_CASE("WP-40c CompoundPart editor flow and linked mesh: scripted scenes against the independent Python reference") {
    if (!GameAvailable()) return;
    Game15 g;
    std::ifstream in(std::string(KSPCORE_TEST_DATA_DIR) + "/wp40c_compound_reference.json", std::ios::binary);
    REQUIRE_MESSAGE(in.good(), "tests/data/wp40c_compound_reference.json missing: run tools/wp40/compound_reference.py");
    const json ref = json::parse(in);
    size_t steps = 0, states = 0, mismatches = 0;
    for (const json& scene : ref["scenes"]) {
        InputLockManager::Reset();
        CompoundScene s;
        const std::string name = scene["name"].get<std::string>();
        s.mirror = scene["mirror"].get<bool>();
        const bool endcap = scene["endcap"].get<bool>();
        LinkedMeshEnvironment::rig = [&](Part&) -> std::optional<LinkedMeshRig> { return ReadRig(ref["rig"], endcap); };
        LinkedMeshEnvironment::clearSelPartGrabOffset = [&s] { s.log.push_back("clearGrab"); };
        auto place = [&](const char* partName, const json& pose) {
            std::unique_ptr<Part> p = g.New(partName);
            p->partTransform.position = Vec(pose[0]);
            p->partTransform.rotation = Quat(pose[1]);
            const uint32_t i = static_cast<uint32_t>(s.parts.size());
            p->fields.craftID = 100u + i;
            p->fields.persistentId = 9000u + i;
            s.parts.push_back(std::move(p));
            return s.parts.back().get();
        };
        for (const json& t : scene["targets"]) place("fuelTank", t);
        s.targets = s.parts.size();
        SaveEnvironment::Current().loadedScene = GameScenes::EDITOR;
        for (const json& t : scene["struts"]) {
            auto* c = dynamic_cast<CompoundPart*>(place("strutConnector", t));
            REQUIRE(c != nullptr);
            c->compoundFields.maxLength = Flt(ref["maxLength"]);
            c->fields.scaleFactor = Flt(ref["scaleFactor"]);
            c->fields.symMethod = static_cast<int>(s.mirror ? SymmetryMethod::Mirror : SymmetryMethod::Radial);
            s.struts.push_back(c);
        }
        if (scene["symmetric"].get<bool>())
            for (CompoundPart* a : s.struts)
                for (CompoundPart* b : s.struts)
                    if (a != b) a->symmetryCounterparts.push_back(b);

        CompoundPart::hooks = {};
        CompoundPart::hooks.editorSelectedPart = [&s]() -> Part* { return s.selected ? s.struts[static_cast<size_t>(s.current)] : nullptr; };
        CompoundPart::hooks.editorSymmetryIsMirror = [&s] { return s.mirror; };
        CompoundPart::hooks.scheduleRaycast = [&s](CompoundPart& p) {
            s.delayed.push_back([&p] { p.raycastTarget(p.compoundFields.direction); });
        };
        CompoundPart::hooks.delayedCallback = [&s](std::function<void()> f) { s.delayed.push_back(std::move(f)); };
        CompoundPart::hooks.mouseRaycastAll = [&s] {
            std::vector<CompoundRayHit> out;
            for (const Hit& h : s.mouseHits) out.push_back(s.Make(h));
            return out;
        };
        CompoundPart::hooks.raycast = [&s](CompoundPart& self, const Vector3f& origin, const Vector3f& direction, float) -> std::optional<CompoundRayHit> {
            s.log.push_back("ray:" + std::to_string(s.IndexOf(&self)) + ":" + Words(origin) + ":" + Words(direction));
            REQUIRE(!s.rays.empty());
            const std::optional<Hit> h = s.rays.front();
            s.rays.erase(s.rays.begin());
            if (!h) return std::nullopt;
            return s.Make(*h);
        };
        CompoundPart::hooks.mouseButtonUp0 = [&s] { return s.up; };
        CompoundPart::hooks.deleteKeyDown = [&s] { return s.del; };
        CompoundPart::hooks.mousePosition = [&s] { return s.mouse; };
        CompoundPart::hooks.worldToScreenPoint = [](const Vector3f& p) { return Vector3f(f32store(fx(p.x) * 100.0), f32store(fx(p.y) * 100.0), p.z); };
        CompoundPart::hooks.isFrozen = [&s](const Part& p) { return s.frozen.count(&p) != 0; };
        CompoundPart::hooks.onTargetLinked = [&s](CompoundPart& p) { s.log.push_back("linked:" + std::to_string(s.IndexOf(&p))); };

        for (CompoundPart* c : s.struts) {
            CModuleLinkedMesh* mesh = nullptr;
            for (size_t i = 0; i < c->Modules().Count(); i++)
                if (auto* m = dynamic_cast<CModuleLinkedMesh*>(c->Modules().GetModule(i))) mesh = m;
            REQUIRE(mesh != nullptr);
            mesh->OnStart(StartState::Editor);
            REQUIRE(mesh->rigged());
            CHECK(c->tweakTargetModule() == static_cast<ICMTweakTarget*>(mesh));
            s.meshes.push_back(mesh);
        }
        s.log.clear();

        size_t index = 0;
        for (const json& step : scene["steps"]) {
            const std::string op = step["op"].get<std::string>();
            s.current = step["strut"].get<int>();
            CompoundPart& c = *s.struts[static_cast<size_t>(s.current)];
            s.log.clear();
            s.rays.clear();
            for (const json& h : step["rays"]) s.rays.push_back(h.is_null() ? std::optional<Hit>() : std::optional<Hit>(ReadHit(h)));
            s.mouseHits.clear();
            for (const json& h : step["hits"]) s.mouseHits.push_back(ReadHit(h));
            s.up = step["up"].get<bool>();
            s.del = step["delete"].get<bool>();
            s.selected = step["selected"].get<bool>();
            if (step.contains("mouse")) s.mouse = Vec(step["mouse"]);
            Part* target = step.contains("target") ? s.parts[static_cast<size_t>(step["target"].get<int>())].get() : nullptr;
            if (op == "attach") {
                c.onPartAttach(nullptr);
            } else if (op == "update") {
                c.onEditorUpdate();
            } else if (op == "detach") {
                c.onPartDetach();
            } else if (op == "startTweak") {
                c.onEditorStartTweak();
            } else if (op == "endTweak") {
                c.onEditorEndTweak();
            } else if (op == "symmetryValues") {
                c.SetSymmetryValues(Vec(step["pos"]), Quat(step["rot"]));
            } else if (op == "move") {
                target->partTransform.position = Vec(step["pos"]);
                target->partTransform.rotation = Quat(step["rot"]);
            } else if (op == "updateTargetCoords") {
                c.UpdateTargetCoords();
            } else if (op == "targetAttach") {
                target->OnEditorAttach();
            } else if (op == "targetDetach") {
                target->OnEditorDetach();
            } else if (op == "targetDestroy") {
                target->OnEditorDestroy();
            } else if (op == "runDelayed") {
                std::vector<std::function<void()>> queue;
                queue.swap(s.delayed);
                for (auto& f : queue) f();
            } else if (op == "destroy") {
                c.OnPartDestroy();
            } else if (op == "freeze") {
                s.frozen.insert(target);
            } else {
                FAIL("unknown step " << op);
            }
            const std::string where = name + " step " + std::to_string(index++) + " (" + op + ")";
            CHECK_MESSAGE(s.rays.empty(), where << ": unused raycast results");
            std::vector<std::string> expected = step["log"].get<std::vector<std::string>>();
            const bool locked = InputLockManager::IsLocked(ControlTypes::EDITOR_EDIT_STAGES);
            bool same = s.log == expected && locked == step["locked"].get<bool>() && s.delayed.size() == step["delayed"].get<size_t>();
            std::string detail = same ? "" : " log / lock / delayed";
            for (size_t i = 0; i < s.struts.size(); i++) {
                const json mine = State(s, i);
                const json& theirs = step["state"][i];
                states++;
                if (mine != theirs) {
                    same = false;
                    for (auto it = theirs.begin(); it != theirs.end(); ++it)
                        if (mine[it.key()] != it.value())
                            detail += " strut" + std::to_string(i) + "." + it.key() + " " + mine[it.key()].dump() + " expected " + it.value().dump();
                }
            }
            steps++;
            if (!same) {
                mismatches++;
                FAIL_CHECK(where << ":" << detail);
                break;
            }
        }
        for (CompoundPart* c : s.struts) c->OnPartDestroy();
        CompoundPart::hooks = {};
        LinkedMeshEnvironment::rig = nullptr;
        LinkedMeshEnvironment::clearSelPartGrabOffset = nullptr;
        for (auto& p : s.parts) p->symmetryCounterparts.clear();
    }
    InputLockManager::Reset();
    MESSAGE(ref["scenes"].size() << " scenes, " << steps << " steps, " << states << " compound states (bit-exact)");
    CHECK(mismatches == 0);
}
