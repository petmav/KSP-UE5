// WP-34a: PartLoader's internal prefabs, InternalModel.cs, InternalProp.cs, InternalModule.cs (ksp/interior/internal_model.hpp).
#include "ksp/interior/internal_model.hpp"

#include <algorithm>

#include "ksp/database/game_database.hpp"
#include "ksp/io/url_dir.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/parts/mu_model.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/save/crew.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "ksp/core/log.hpp"

namespace KSPLoc = ksp::KSP::Localization;

namespace ksp::interior {

// ---- the transform tree ------------------------------------------------------------------------------------------------------

Node* Node::AddChild(const std::string& childName) {
    children.push_back(std::make_unique<Node>());
    children.back()->name = childName;
    children.back()->parent = this;
    return children.back().get();
}

std::unique_ptr<Node> Node::Clone() const {
    auto n = std::make_unique<Node>();
    n->name = name;
    n->position = position;
    n->rotation = rotation;
    n->scale = scale;
    n->components = components;
    n->clips = clips;
    n->standIn = standIn;
    n->hasBox = hasBox;
    n->boxCenter = boxCenter;
    n->boxSize = boxSize;
    for (const auto& c : children) {
        auto k = c->Clone();
        k->parent = n.get();
        n->children.push_back(std::move(k));
    }
    return n;
}

// UnityEngine.Transform child search used by InternalProp.FindModelTransform (InternalProp.cs:127)
Node* Node::Find(const std::string& childName) {
    if (name == childName) return this;
    for (const auto& c : children)
        if (Node* n = c->Find(childName)) return n;
    return nullptr;
}

// UnityEngine.Component search used by InternalProp.FindModelComponent (InternalProp.cs:187)
Node* Node::FindComponent(const std::string& childName, unsigned component) {
    if ((childName.empty() || name == childName) && (components & component) != 0) return this;
    for (const auto& c : children)
        if (Node* n = c->FindComponent(childName, component)) return n;
    return nullptr;
}

void Node::CollectComponents(const std::string& childName, unsigned component, std::vector<Node*>& out) {
    if ((childName.empty() || name == childName) && (components & component) != 0) out.push_back(this);
    for (const auto& c : children) c->CollectComponents(childName, component, out);
}

void Node::CollectClip(const std::string& clip, std::vector<Node*>& out) {
    if (std::find(clips.begin(), clips.end(), clip) != clips.end()) out.push_back(this);
    for (const auto& c : children) c->CollectClip(clip, out);
}

Vector3f Node::PointToRoot(Vector3f local) const {
    for (const Node* n = this; n != nullptr; n = n->parent) local = n->position + n->rotation * Vector3f::Scale(n->scale, local);
    return local;
}

Quaternionf Node::RotationToRoot() const {
    Quaternionf r = rotation;
    for (const Node* n = parent; n != nullptr; n = n->parent) r = n->rotation * r;
    return r;
}

namespace {

// the box around a collider as the chunk stores it: what a shell casts the mouse's ray against
void ColliderBox(const mu::ColliderChunk& c, Node& n) {
    n.hasBox = true;
    n.boxCenter = c.center;
    switch (c.kind) {
        case mu::ColliderKind::Box: n.boxSize = c.size; break;
        case mu::ColliderKind::Sphere: n.boxSize = Vector3f(2.0f * c.radius, 2.0f * c.radius, 2.0f * c.radius); break;
        case mu::ColliderKind::Capsule: {
            const float d = 2.0f * c.radius, h = c.height > d ? c.height : d;
            n.boxSize = Vector3f(c.direction == 0 ? h : d, c.direction == 1 ? h : d, c.direction == 2 ? h : d);
            break;
        }
        default: {
            if (c.mesh.vertices.empty()) {
                n.hasBox = false;
                break;
            }
            Vector3f lo = c.mesh.vertices.front(), hi = lo;
            for (const Vector3f& v : c.mesh.vertices) {
                lo = Vector3f(v.x < lo.x ? v.x : lo.x, v.y < lo.y ? v.y : lo.y, v.z < lo.z ? v.z : lo.z);
                hi = Vector3f(v.x > hi.x ? v.x : hi.x, v.y > hi.y ? v.y : hi.y, v.z > hi.z ? v.z : hi.z);
            }
            n.boxCenter = (lo + hi) * 0.5f;
            n.boxSize = hi - lo;
            break;
        }
    }
}

std::unique_ptr<Node> FromMu(const mu::Node& m) {
    auto n = std::make_unique<Node>();
    n->name = m.name;
    n->position = m.position;
    n->rotation = m.rotation;
    n->scale = m.scale;
    if (!m.meshRenderers.empty() || !m.skinnedRenderers.empty()) n->components |= kRenderer;
    if (!m.cameras.empty()) n->components |= kCamera;
    if (!m.lights.empty()) n->components |= kLight;
    if (!m.colliders.empty()) n->components |= kCollider;
    if (!m.colliders.empty()) ColliderBox(m.colliders.front(), *n);
    for (const mu::AnimationChunk& a : m.animations)
        for (const mu::AnimClip& c : a.clips) n->clips.push_back(c.name);
    for (const mu::Node& c : m.children) {
        auto k = FromMu(c);
        k->parent = n.get();
        n->children.push_back(std::move(k));
    }
    return n;
}

// a stand-in for a transform of a model that cannot be read
Node* StandIn(Node& root, const std::string& name, unsigned components, const std::string& clip = std::string()) {
    for (const auto& c : root.children)
        if (c->standIn && c->name == name) return c.get();
    Node* n = root.AddChild(name);
    n->standIn = true;
    n->components = components;
    if (!clip.empty()) n->clips.push_back(clip);
    return n;
}

std::string Value(const ConfigNode& node, const char* key, const char* fallback = "") {
    const std::string* v = node.GetValuePtr(key);
    return v != nullptr ? *v : std::string(fallback);
}

}  // namespace

// ---- the library -------------------------------------------------------------------------------------------------------------

// PartLoader.CompileInternalProps (PartLoader.cs:1642) and PartLoader.CompileInternalSpaces (PartLoader.cs:1713); built on first use here
void Library::Compile(const GameDatabase& db) {
    db_ = &db;
    props_.clear();
    spaces_.clear();
    for (const char* type : {"PROP", "INTERNAL"}) {
        for (io::UrlConfig* c : db.GetConfigs(type)) {
            if (!c->config().HasValue("name")) {  // :1669 / :1743
                log::Info(std::string(type[0] == 'P' ? "LoadInternalProp '" : "LoadInternalPart '") + c->url() + "' FAILED: Config invalid");
                continue;
            }
            Definition d;
            d.name = Value(c->config(), "name");
            d.url = c->url();
            d.dirUrl = c->parent()->parent()->url();
            d.config = c->configPtr();
            (type[0] == 'P' ? props_ : spaces_).push_back(std::move(d));
        }
    }
    if (!read_) {
        read_ = [this](const std::string& url) -> std::unique_ptr<Node> {
            io::UrlFile* f = db_ != nullptr ? db_->GetModelFile(url) : nullptr;
            if (f == nullptr) return nullptr;
            try {
                const mu::Model m = mu::ReadModelFile(f->fullPath());
                return FromMu(m.root);
            } catch (const std::exception&) {  // PartReader.Read logs and returns what it has; an empty placeholder has nothing
                return nullptr;
            }
        };
    }
}

const Definition* Library::Prop(const std::string& name) const {
    for (const Definition& d : props_)
        if (d.name == name) return &d;
    return nullptr;
}

const Definition* Library::Space(const std::string& name) const {
    for (auto it = spaces_.rbegin(); it != spaces_.rend(); ++it)
        if (it->name == name) return &*it;
    return nullptr;
}

// PartLoader.cs:1896 CompileModel
const CompiledModel& Library::Model(const Definition& d) const {
    if (d.model) return *d.model;
    auto out = std::make_shared<CompiledModel>();
    out->root = std::make_unique<Node>();
    out->root->name = "part";
    Node* holder = nullptr;
    const auto ensureHolder = [&] {
        if (holder == nullptr) holder = out->root->AddChild("model");
    };
    const std::vector<ConfigNode*> nodes = d.config->GetNodes("MODEL");
    int modelIndex = 0;
    if (!nodes.empty()) {
        for (const ConfigNode* m : nodes) {
            const std::string url = Value(*m, "model");
            ModelEntry e;
            e.url = url;
            if (m->HasValue("parent")) e.parent = Value(*m, "parent");
            if (m->HasValue("name")) e.name = Value(*m, "name");
            if (m->HasValue("scale")) e.scale = ConfigNode::ParseVector3(Value(*m, "scale"));
            if (m->HasValue("position")) e.position = ConfigNode::ParseVector3(Value(*m, "position"));
            if (m->HasValue("rotation")) e.rotation = UnityNative::Euler(ConfigNode::ParseVector3(Value(*m, "rotation")));
            out->entries.push_back(e);
            for (const std::string& t : m->GetValues("texture")) {
                const size_t sep = t.find_first_of(":,;");
                if (sep == std::string::npos) continue;
                out->textureSwaps.push_back(std::to_string(modelIndex) + ":" + t);
                out->entries.back().textures.push_back(t);
            }
            ++modelIndex;
            std::unique_ptr<Node> prefab = read_ ? read_(url) : nullptr;
            if (!prefab) continue;
            ensureHolder();
            Node* to = holder;
            if (!e.parent.empty())
                for (const auto& c : holder->children)
                    if (c->name == e.parent) to = c.get();  // Transform.Find: a direct child
            prefab->parent = to;
            prefab->position = e.position;  // NestToParent, then the values of the MODEL node
            prefab->rotation = e.rotation;
            prefab->scale = e.scale;
            if (!e.name.empty()) prefab->name = e.name;
            to->children.push_back(std::move(prefab));
            out->loaded = true;
        }
    } else {  // the first model of the config's directory
        const GameDatabase::ModelInfo* info = db_ != nullptr ? db_->GetModelPrefabIn(d.dirUrl) : nullptr;
        const std::string url = info != nullptr ? info->name : d.dirUrl + "/model";
        ModelEntry e;
        e.url = url;
        out->entries.push_back(e);
        std::unique_ptr<Node> prefab = read_ ? read_(url) : nullptr;
        if (prefab) {
            ensureHolder();
            prefab->parent = holder;
            prefab->position = Vector3f();
            prefab->rotation = Quaternionf::identity();
            holder->children.push_back(std::move(prefab));
            out->loaded = true;
        }
    }
    ensureHolder();  // the `model` transform that InternalModel.Load looks for
    d.model = out;
    return *d.model;
}

// ---- InternalModule / InternalProp -------------------------------------------------------------------------------------------

// InternalModule.cs:55
void InternalModule::Load(const ConfigNode& node) {
    LoadFields(node);
    OnAwake();
}
InternalModel& InternalModule::model() const { return *prop->internalModel; }
Part& InternalModule::part() const { return *model().part; }
Vessel* InternalModule::vessel() const { return model().part != nullptr ? model().part->vessel : nullptr; }

Output& InternalModule::Out(OutputKind kind, const std::string& target) {
    for (Output& o : outputs)
        if (o.kind == kind && o.target == target) return o;
    outputs.emplace_back();
    outputs.back().kind = kind;
    outputs.back().target = target;
    return outputs.back();
}

Node& InternalProp::SearchRoot() const { return hasModel ? *node : internalModel->root; }

// InternalProp.cs:127
Node* InternalProp::FindModelTransform(const std::string& name) const {
    Node& root = SearchRoot();
    if (Node* n = root.Find(name)) return n;
    const bool data = hasModel ? hasModelData : internalModel->hasModelData;
    return data ? nullptr : StandIn(root, name, kCamera | kRenderer | kLight | kCollider);
}

// InternalProp.cs:187
Node* InternalProp::FindModelComponent(const std::string& name, unsigned component) const {
    Node& root = SearchRoot();
    if (Node* n = root.FindComponent(name, component)) return n;
    const bool data = hasModel ? hasModelData : internalModel->hasModelData;
    return data ? nullptr : StandIn(root, name, kCamera | kRenderer | kLight | kCollider);
}

// InternalProp.cs:234: FindModelComponents<T>(childName) passes "" on
std::vector<Node*> InternalProp::FindModelComponents(unsigned component) const {
    std::vector<Node*> out;
    SearchRoot().CollectComponents(std::string(), component, out);
    return out;
}

// InternalProp.cs:282
std::vector<Node*> InternalProp::FindModelAnimators(const std::string& clip) const {
    std::vector<Node*> out;
    Node& root = SearchRoot();
    root.CollectClip(clip, out);
    const bool data = hasModel ? hasModelData : internalModel->hasModelData;
    if (out.empty() && !data) out.push_back(StandIn(root, "animation:" + clip, 0, clip));
    return out;
}

// InternalProp.cs:37 / :46
InternalModule* InternalProp::AddModule(const ConfigNode& config) {
    if (!config.HasValue("name")) {
        log::Error("Cannot add a Module because ConfigNode contains no module name");
        return nullptr;
    }
    const std::string name = Value(config, "name");
    std::unique_ptr<InternalModule> m = MakeModule(name);
    if (!m) {
        log::Error("Cannot find an InternalModule of typename '" + name + "'");
        return nullptr;
    }
    m->prop = this;
    m->className = name;
    m->moduleID = static_cast<int>(modules.size());
    modules.push_back(std::move(m));
    modules.back()->Load(config);
    return modules.back().get();
}

// InternalProp.cs:57
void InternalProp::Load(const ConfigNode& config) {
    node->position = config.HasValue("position") ? ConfigNode::ParseVector3(Value(config, "position")) : Vector3f();
    node->rotation = config.HasValue("rotation") ? ConfigNode::ParseQuaternion(Value(config, "rotation")) : Quaternionf::identity();
    node->scale = config.HasValue("scale") ? ConfigNode::ParseVector3(Value(config, "scale")) : Vector3f(1.0f, 1.0f, 1.0f);
    for (const auto& child : config.nodes())
        if (child->name == "MODULE") AddModule(*child);
}

void InternalProp::OnAwake() {
    for (const auto& m : modules) m->OnAwake();
}
void InternalProp::OnUpdate() {
    for (const auto& m : modules) m->OnUpdate();
}

// ---- InternalButton ----------------------------------------------------------------------------------------------------------

// InternalButton.OnMouseDown (InternalButton.cs:71)
void InternalButton::MouseDown(double now) {
    if (onDown) onDown();
    isMouseDown = true;
    if (!isTapStarted) {  // :139 TapRoutine starts
        isTapStarted = true;
        tapped = false;
        endTime = now + 0.2f;
    } else if (tapped && now < endTime) {  // :159 the second press inside the window
        if (onDoubleTap) onDoubleTap();
        isTapStarted = false;
    }
}
// InternalButton.OnMouseUp (InternalButton.cs:87)
void InternalButton::MouseUp(double now) {
    isMouseDown = false;
    if (onUp) onUp();
    if (isTapStarted && !tapped && now < endTime) {  // :146
        tapped = true;
        if (onTap) onTap();
        endTime = now + 0.2f;
    }
}
// InternalButton.OnMouseDrag (InternalButton.cs:115)
void InternalButton::MouseDrag(float dx, float dy) {
    if (isMouseDown && onDrag) onDrag(dx, dy);
}
void InternalButton::Tick(double now) {
    if (isTapStarted && now >= endTime) isTapStarted = false;
}

// ---- InternalSeat ------------------------------------------------------------------------------------------------------------

void InternalSeat::LoadFields(const ConfigNode& n) {
    const auto str = [&](const char* k, std::string& v) {
        if (n.HasValue(k)) v = Value(n, k);
    };
    const auto vec = [&](const char* k, Vector3f& v) {
        if (n.HasValue(k)) v = ConfigNode::ParseVector3(Value(n, k));
    };
    str("seatTransformName", seatTransformName);
    str("displayseatName", displayseatName);
    str("displayseatIndex", displayseatIndex);
    str("portraitCameraName", portraitCameraName);
    if (n.HasValue("allowCrewHelmet")) {
        const std::string v = Value(n, "allowCrewHelmet");
        allowCrewHelmet = !(v == "False" || v == "false");
    }
    vec("kerbalEyeOffset", kerbalEyeOffset);
    vec("kerbalScale", kerbalScale);
    vec("kerbalOffset", kerbalOffset);
    vec("portraitOffset", portraitOffset);
}

// InternalSeat.cs:74
void InternalSeat::OnAwake() {
    seatTransform = prop->FindModelTransform(seatTransformName);
    if (seatTransform == nullptr) log::Info("InternalSeat: Cannot find seatTransform of name '" + seatTransformName + "'");
    if (portraitCamera == nullptr && !portraitCameraName.empty()) {
        portraitCamera = prop->FindModelComponent(portraitCameraName, kCamera);
        if (portraitCamera == nullptr) log::Info("InternalSeat: Cannot find portraitCamera of name '" + portraitCameraName + "'");
    }
    // Localizer.cs:139: displayseatName is never null (the field's initializer), so this is always the formatted branch
    displayName = KSPLoc::Localizer::Format(displayseatName, std::vector<std::string>{displayseatIndex});
}

// InternalSeat.cs:51 (the Kerbal prefab itself is the shell's: the seat records that it is occupied)
void InternalSeat::SpawnCrew() {
    if (crew != nullptr) spawned = true;
}
// InternalSeat.cs:66
void InternalSeat::DespawnCrew() { spawned = false; }

// ---- InternalModel -----------------------------------------------------------------------------------------------------------

void InternalModel::Instantiate(const Definition& space) {
    const CompiledModel& m = library->Model(space);
    internalName = space.name;
    root.name = space.name;
    hasModelData = m.loaded;
    textureSwaps = m.textureSwaps;
    entries = m.entries;
    for (const auto& c : m.root->children) {
        auto k = c->Clone();
        k->parent = &root;
        root.children.push_back(std::move(k));
    }
    Load(*space.config);
}

// InternalModel.cs:298
void InternalModel::Load(const ConfigNode& node) {
    for (const auto& child : node.nodes()) {
        if (child->name == "PROP") AddProp(*child);
        if (child->name == "MODULE") AddPropModule(*child);
    }
    if (node.HasValue("scaleAll")) root.scale = Vector3f::Scale(root.scale, ConfigNode::ParseVector3(Value(node, "scaleAll")));
    if (Node* model = root.Find("model")) {
        Vector3f offset;
        Vector3f scale(1.0f, 1.0f, 1.0f);
        if (node.HasValue("offset")) {
            offset = ConfigNode::ParseVector3(Value(node, "offset"));
            model->position += offset;
        }
        if (node.HasValue("scale")) {
            scale = ConfigNode::ParseVector3(Value(node, "scale"));
            model->scale = Vector3f::Scale(model->scale, scale);
        }
        for (const auto& p : props) {
            p->node->position += offset;
            p->node->scale = Vector3f::Scale(p->node->scale, scale);
        }
    }
}

void InternalModel::AddSeats(InternalProp& prop) {
    for (const auto& m : prop.modules)
        if (auto* s = dynamic_cast<InternalSeat*>(m.get())) seats.push_back(s);
}

// InternalModel.cs:282
InternalProp* InternalModel::AddProp(const ConfigNode& config) {
    if (!config.HasValue("name")) {
        log::Error("Cannot add a Prop because ConfigNode contains no prop name");
        return nullptr;
    }
    const std::string name = Value(config, "name");
    const Definition* d = library->Prop(name);
    if (d == nullptr) {
        log::Info("Cannot find InternalProp '" + name + "'");
        return nullptr;
    }
    const CompiledModel& m = library->Model(*d);
    auto p = std::make_unique<InternalProp>();
    p->internalModel = this;
    p->propName = name;
    p->hasModel = true;
    p->hasModelData = m.loaded;
    p->entries = m.entries;
    auto clone = m.root->Clone();  // PartLoader.GetInternalProp: a copy of the prop prefab
    clone->name = name;
    clone->parent = &root;
    p->node = clone.get();
    root.children.push_back(std::move(clone));
    for (const std::string& t : m.textureSwaps) textureSwaps.push_back(t);
    p->Load(*d->config);  // the prefab's own PROP config (PartLoader.cs:1690)
    p->propID = static_cast<int>(props.size());
    p->Load(config);  // InternalModel.cs:345: the placement in this interior
    AddSeats(*p);
    props.push_back(std::move(p));
    return props.back().get();
}

// InternalModel.cs:312
InternalProp* InternalModel::AddPropModule(const ConfigNode& config) {
    auto p = std::make_unique<InternalProp>();
    p->internalModel = this;
    p->propID = static_cast<int>(props.size());
    p->hasModel = false;
    Node* n = root.AddChild("Module");
    p->node = n;
    p->AddModule(config);
    if (!p->modules.empty()) {
        p->propName = "Module " + p->modules.front()->className;
        n->name = p->propName;
    }
    AddSeats(*p);
    props.push_back(std::move(p));
    return props.back().get();
}

// InternalModel.cs:30
void InternalModel::Initialize(Part& p) {
    part = &p;
    UpdatePose();
    for (const auto& prop : props) prop->OnAwake();
    if (p.fields.CrewCapacity != static_cast<int>(seats.size()))
        log::Warning("InternalModel error: Part Crew capacity is " + std::to_string(p.fields.CrewCapacity) + ", but " +
                     std::to_string(seats.size()) + " seats are defined in internal model");
    for (InternalSeat* s : seats) {
        s->taken = false;
        s->crew = nullptr;
    }
    for (const auto& c : p.protoModuleCrew)
        if (c->seatIdx != -1) AssignToSeat(c);
    for (const auto& c : p.protoModuleCrew) {
        if (c->seatIdx != -1) continue;
        c->seatIdx = GetNextAvailableSeatIndex();
        if (c->seatIdx == -1)
            log::Error("Internal Model error: Crewmember " + c->name().value_or(std::string()) +
                       " couldn't be seated because the internal model doesn't have any more seats defined.");
        else
            AssignToSeat(c);
    }
}

// InternalModel.Initialize (InternalModel.cs:30): rotation * Euler(90, 180, 0)
void InternalModel::UpdatePose() {
    tmporgPos_ = part->fields.orgPos;
    tmporgRot_ = part->fields.orgRot;
    root.position = tmporgPos_;
    root.rotation = UnityNative::TransformRotation(tmporgRot_) * UnityNative::Euler(Vector3f(90.0f, 180.0f, 0.0f));
}

// InternalModel.cs:84
void InternalModel::AssignToSeat(const std::shared_ptr<ProtoCrewMember>& crew) {
    // seats[-n] would throw in the C# (IndexOutOfRange); a negative index other than -1 cannot be saved by the game
    if (crew->seatIdx >= 0 && crew->seatIdx < static_cast<int>(seats.size())) {
        seats[static_cast<size_t>(crew->seatIdx)]->crew = crew;
        seats[static_cast<size_t>(crew->seatIdx)]->taken = true;
    } else {
        log::Error("Internal Model error: Crewmember " + crew->name().value_or(std::string()) + "'s seat index exceeds internal model seat count!");
    }
}

// InternalModel.cs:138
InternalSeat* InternalModel::GetNextAvailableSeat() {
    for (InternalSeat* s : seats)
        if (!s->taken) return s;
    return nullptr;
}
// InternalModel.cs:160
int InternalModel::GetNextAvailableSeatIndex() {
    const auto it = std::find(seats.begin(), seats.end(), GetNextAvailableSeat());
    return it == seats.end() ? -1 : static_cast<int>(it - seats.begin());
}
// InternalModel.cs:165
bool InternalModel::SitKerbalAt(const std::shared_ptr<ProtoCrewMember>& crew, InternalSeat* seat) {
    if (seat == nullptr || seat->taken) return false;
    seat->crew = crew;
    seat->taken = true;
    crew->seatIdx = static_cast<int>(std::find(seats.begin(), seats.end(), seat) - seats.begin());
    return true;
}
// InternalModel.cs:178
void InternalModel::UnseatKerbalAt(InternalSeat& seat) {
    if (!seat.taken) {
        log::Warning("Internal Model Error: Seat is Empty, Cannot unseat.");
        return;
    }
    seat.crew->seatIdx = -1;
    seat.crew = nullptr;
    seat.taken = false;
    if (seat.spawned) seat.DespawnCrew();
}
// InternalModel.cs:197
void InternalModel::UnseatKerbal(ProtoCrewMember& crew) {
    for (InternalSeat* s : seats)
        if (s->crew.get() == &crew) UnseatKerbalAt(*s);
    crew.seatIdx = -1;
}
void InternalModel::SpawnCrew() {
    for (InternalSeat* s : seats) s->SpawnCrew();
}
void InternalModel::DespawnCrew() {
    for (InternalSeat* s : seats) s->DespawnCrew();
}

// InternalModel.OnUpdate (InternalModel.cs:339)
void InternalModel::OnUpdate(bool internalCameraMode) {
    if (tmporgPos_ != part->fields.orgPos || tmporgRot_ != part->fields.orgRot) UpdatePose();
    if (!internalCameraMode) return;
    for (const auto& p : props) p->OnUpdate();
}

// InternalButton.Create (InternalButton.cs:26)
InternalButton& InternalModel::Button(Node& node, InternalModule* owner) {
    for (const auto& b : buttons)
        if (b->node == &node) return *b;
    buttons.push_back(std::make_unique<InternalButton>());
    buttons.back()->node = &node;
    buttons.back()->owner = owner;
    return *buttons.back();
}

bool InternalModel::SitKerbalAtNextSeat(ProtoCrewMember& crew) {
    InternalSeat* s = GetNextAvailableSeat();
    return s != nullptr && SitKerbalAt(crew.shared_from_this(), s);
}
bool InternalModel::SitKerbalAtIndex(ProtoCrewMember& crew, int seatIndex) {
    if (seatIndex < 0 || seatIndex >= static_cast<int>(seats.size())) return false;
    SitKerbalAt(crew.shared_from_this(), seats[static_cast<size_t>(seatIndex)]);
    return true;
}

}  // namespace ksp::interior
