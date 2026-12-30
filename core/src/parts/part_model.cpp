// WP-UE-10: the model of one loaded part. See ksp/parts/part_model.hpp.
#include "ksp/parts/part_model.hpp"

#include <algorithm>
#include <functional>

#include "ksp/parts/part.hpp"
#include "ksp/unity/quaternion_native.hpp"

namespace ksp {

namespace {

// WP-UE-62: the box of the node's renderer meshes, for the BoxCollider a broken-off piece gets (ModuleDeployablePart.cs:955)
void RenderBounds(mu::Node& n) {
    Vector3f low, high;
    bool any = false;
    const auto add = [&low, &high, &any](const mu::RenderMesh& m) {
        for (const Vector3f& v : m.vertices) {
            if (!any) low = high = v, any = true;
            low = Vector3f(std::min(low.x, v.x), std::min(low.y, v.y), std::min(low.z, v.z));
            high = Vector3f(std::max(high.x, v.x), std::max(high.y, v.y), std::max(high.z, v.z));
        }
    };
    if (!n.meshRenderers.empty())
        for (const mu::RenderMesh& m : n.meshFilters) add(m);
    for (const mu::SkinnedRendererChunk& s : n.skinnedRenderers) add(s.mesh);
    if (!any) return;
    n.renderCenter = (low + high) * 0.5f;
    n.renderSize = high - low;
}

void StripNode(mu::Node& n) {
    RenderBounds(n);
    n.meshFilters.clear();
    n.meshFilters.shrink_to_fit();
    n.cameras.clear();
    n.particleEmitters.clear();
    for (mu::SkinnedRendererChunk& s : n.skinnedRenderers) s = mu::SkinnedRendererChunk();
    for (mu::Node& c : n.children) StripNode(c);
}

bool Same(const Vector3f& a, const Vector3f& b) { return a.x == b.x && a.y == b.y && a.z == b.z; }
bool Same(const Quaternionf& a, const Quaternionf& b) { return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w; }  // not operator== (Unity's approximate one)

}  // namespace

void PartModelPrototype::StripRenderData(mu::Model& model) {
    for (mu::MaterialChunk& m : model.materials) m.properties.clear();  // (WP-48a: the names stay, ModuleColorChanger.cs:253)
    model.textures.clear();
    StripNode(model.root);
}

PartModel::PartModel(Part& part, std::shared_ptr<const PartModelPrototype> prototype) : part_(&part), prototype_(std::move(prototype)) {
    rig_ = prototype_ ? std::make_shared<mu::PartModelRig>(prototype_->rig) : std::make_shared<mu::PartModelRig>();
    for (const mu::RigAnimation& ra : rig_->Animations()) {
        auto a = std::make_shared<Animation>();
        for (const mu::AnimClip& c : ra.chunk->clips) a->AddClip(c.name, c.Length(), static_cast<WrapMode>(c.wrapMode));
        if (ra.chunk->playAutomatically && !ra.chunk->defaultClip.empty()) a->Play(ra.chunk->defaultClip);
        animations_.push_back(std::move(a));
    }
}

const PartModel::Link* PartModel::LinkOf(int node) const {
    for (const Link& l : links_)
        if (l.node == node) return &l;
    return nullptr;
}

bool PartModel::Left(int node) const {
    if (links_.empty()) return false;
    for (int i = node; i >= 0; i = rig_->At(i).parent)
        if (LinkOf(i) != nullptr) return true;
    return false;
}

int PartModel::Find(const std::string& name) const {
    if (links_.empty()) return rig_->Find(name);
    for (int i : rig_->FindAll(name))
        if (!Left(i)) return i;
    return -1;
}

std::vector<int> PartModel::FindAll(const std::string& name) const {
    std::vector<int> all = rig_->FindAll(name);
    if (!links_.empty()) all.erase(std::remove_if(all.begin(), all.end(), [this](int i) { return Left(i); }), all.end());
    return all;
}

int PartModel::FindHeld(const std::string& name) const { return rig_->Find(name); }

// Transform.parent's setter = SetParent(p, worldPositionStays: true): the local pose under the other part that keeps the world pose (native Transform maths,
// one float32 rounding per operation). Part transforms are not scaled (Part.cs: partTransform.localScale is one).
void PartModel::Reparent(int node, Part& other) {
    links_.erase(std::remove_if(links_.begin(), links_.end(), [node](const Link& l) { return l.node == node; }), links_.end());
    const mu::RigPose p = rig_->PartSpace(node);
    const PartTransform& own = part_->partTransform;
    const PartTransform& to = other.partTransform;
    const Vector3f offset = mu::RotateNative(own.rotation, p.position);
    const Vector3f world(own.position.x + offset.x, own.position.y + offset.y, own.position.z + offset.z);
    const Quaternionf inverse = UnityNative::Inverse(to.rotation);
    Link l;
    l.node = node;
    l.other = other.model;
    l.position = mu::RotateNative(inverse, Vector3f(world.x - to.position.x, world.y - to.position.y, world.z - to.position.z));
    l.rotation = UnityNative::Multiply(inverse, UnityNative::Multiply(own.rotation, p.rotation));
    l.scale = p.scale;
    links_.push_back(std::move(l));
    ++linkVersion_;
}

Part* PartModel::ParentPart(int node) const {
    const Link* l = LinkOf(node);
    if (l == nullptr || l->detached) return nullptr;
    const std::shared_ptr<PartModel> other = l->other.lock();
    return other ? other->part_ : nullptr;
}

mu::RigPose PartModel::PoseOf(int node, Part*& part) const {
    const Link* l = LinkOf(node);
    const std::shared_ptr<PartModel> other = l != nullptr && !l->detached ? l->other.lock() : nullptr;
    if (other) {
        part = other->part_;
        mu::RigPose pose;
        pose.position = l->position;
        pose.rotation = l->rotation;
        pose.scale = l->scale;
        return pose;
    }
    part = part_;
    return rig_->PartSpace(node);
}

void PartModel::Detach(int node) {
    links_.erase(std::remove_if(links_.begin(), links_.end(), [node](const Link& l) { return l.node == node; }), links_.end());
    Link l;
    l.node = node;
    l.detached = true;
    links_.push_back(std::move(l));
    ++linkVersion_;
}

bool PartModel::Detached(int node) const {
    const Link* l = LinkOf(node);
    return l != nullptr && l->detached;
}

void PartModel::Restore(int node) {
    for (int i = node; i < static_cast<int>(rig_->NodeCount()); ++i) {  // preorder: the subtree is one block
        if (!rig_->IsChildOf(i, node)) break;
        const mu::RigNode& prefab = rig_->PrefabAt(i);
        rig_->SetLocal(i, prefab.lp, prefab.lr);
        rig_->SetLocalScale(i, prefab.ls);
        rig_->SetActive(i, true);
        const size_t before = links_.size();
        links_.erase(std::remove_if(links_.begin(), links_.end(), [i](const Link& l) { return l.node == i; }), links_.end());
        if (links_.size() != before) ++linkVersion_;
    }
}

void PartModel::Sample(size_t animation, const AnimationState& state, float time) {
    const int clip = rig_->Animations()[animation].FindClip(state.name);
    if (clip < 0) return;
    if (time < 0.0f) time = 0.0f;
    if (time > state.length) time = state.length;
    rig_->SampleClip(static_cast<int>(animation), clip, time);
    for (const mu::AnimCurve& c : rig_->Animations()[animation].chunk->clips[static_cast<size_t>(clip)].curves)
        if (c.type == static_cast<int32_t>(mu::AnimationType::Material)) {
            colorTimes_[{animation, clip}] = time;
            break;
        }
}

void PartModel::AnimatedColors(std::vector<MaterialColor>& out) const {
    const size_t first = out.size();
    for (const auto& [key, time] : colorTimes_) {
        const mu::RigAnimation& ra = rig_->Animations()[key.first];
        for (const mu::AnimCurve& c : ra.chunk->clips[static_cast<size_t>(key.second)].curves) {
            // "_EmissiveColor.r": the colour properties; a curve of a float property is not a colour
            const size_t dot = c.property.rfind('.');
            if (c.type != static_cast<int32_t>(mu::AnimationType::Material) || c.keys.empty() || dot == std::string::npos || dot + 2 != c.property.size()) continue;
            const size_t component = std::string("rgba").find(c.property[dot + 1]);
            const int node = c.path.empty() ? ra.owner : rig_->FindPath(ra.owner, c.path);
            if (component == std::string::npos || node < 0) continue;
            const std::string property = c.property.substr(0, dot);
            // a later clip of the list writes over an earlier one
            MaterialColor* entry = nullptr;
            for (size_t i = first; i < out.size() && entry == nullptr; ++i)
                if (out[i].node == node && out[i].property == property) entry = &out[i];
            if (entry == nullptr) {
                out.push_back({node, false, property, Color(0.0f, 0.0f, 0.0f, 1.0f)});
                entry = &out.back();
            }
            std::vector<Keyframe> keys;
            keys.reserve(c.keys.size());
            for (const mu::AnimKey& k : c.keys) keys.emplace_back(k.time, k.value, k.inTangent, k.outTangent);
            AnimationCurve curve(keys);
            curve.SetPreWrapMode(WrapMode::ClampForever);
            curve.SetPostWrapMode(WrapMode::ClampForever);
            const float v = curve.Evaluate(time);
            (component == 0 ? entry->color.r : component == 1 ? entry->color.g : component == 2 ? entry->color.b : entry->color.a) = v;
        }
    }
}

void PartModel::SampleState(size_t animation, const std::string& clip, float time) {
    if (animation >= animations_.size()) return;
    if (const AnimationState* s = (*animations_[animation])[clip]) Sample(animation, *s, time);
}

void PartModel::UpdateAnimations(float deltaTime) {
    struct Playing {
        const AnimationState* state;
        bool backwards;
    };
    std::vector<Playing> playing;
    for (size_t k = 0; k < animations_.size(); ++k) {
        Animation& a = *animations_[k];
        if (a.animatePhysics || !a.isPlaying()) continue;
        playing.clear();
        for (const auto& s : a.States())
            if (s->enabled && s->weight > 0.0f) playing.push_back({s.get(), s->speed < 0.0f});
        a.Tick(deltaTime);
        std::stable_sort(playing.begin(), playing.end(), [](const Playing& x, const Playing& y) { return x.state->layer < y.state->layer; });
        for (const Playing& p : playing) {
            float time = p.state->time;
            if (!p.state->enabled) time = p.backwards ? 0.0f : p.state->length;  // it reached its end in this update
            Sample(k, *p.state, time);
        }
    }
}

const std::vector<PartModel::NodeState>& PartModel::Changes() {
    // the parts the re-parented transforms ride on: a dead one takes its transform with it
    uint64_t parents = 0;
    for (const Link& l : links_)
        if (!l.detached && !l.other.expired()) ++parents;
    if (seenRig_ == rig_->Version() && seenLinks_ == linkVersion_ && seenParents_ == parents) return changes_;
    seenRig_ = rig_->Version();
    seenLinks_ = linkVersion_;
    seenParents_ = parents;
    ++computations_;
    changes_.clear();
    std::vector<char> visible(rig_->NodeCount());
    for (size_t i = 0; i < rig_->NodeCount(); ++i) {  // preorder: a parent comes before its children
        const int node = static_cast<int>(i);
        const mu::RigNode& n = rig_->At(node);
        const mu::RigNode& prefab = rig_->PrefabAt(node);
        const Link* l = links_.empty() ? nullptr : LinkOf(node);
        NodeState s;
        s.node = node;
        s.position = n.lp;
        s.rotation = n.lr;
        s.scale = n.ls;
        bool above = n.parent < 0 || visible[static_cast<size_t>(n.parent)] != 0;
        if (l != nullptr) {
            const std::shared_ptr<PartModel> other = l->other.lock();
            above = !l->detached && other != nullptr;
            if (above) {
                s.parent = other->part_;
                s.position = l->position;
                s.rotation = l->rotation;
                s.scale = l->scale;
            }
        }
        visible[i] = above && n.active;
        s.hidden = visible[i] == 0;
        if (s.hidden || s.parent != nullptr || !Same(n.lp, prefab.lp) || !Same(n.lr, prefab.lr) || !Same(n.ls, prefab.ls)) changes_.push_back(s);
    }
    return changes_;
}

// ---- WP-48a ---------------------------------------------------------------------------------------------------------------------------------------

std::vector<int> PartModel::ModelNodes(bool activeOnly) const {
    std::vector<int> out;
    if (!rig_->Valid()) return out;
    std::vector<int> stack{0};
    while (!stack.empty()) {
        const int n = stack.back();
        stack.pop_back();
        if (LinkOf(n) != nullptr) continue;  // it left the model, with everything below it
        if (activeOnly && !rig_->At(n).active) continue;
        out.push_back(n);
        const std::vector<int>& c = rig_->At(n).children;
        stack.insert(stack.end(), c.rbegin(), c.rend());
    }
    return out;
}

bool PartModel::HasMeshRenderer(int node) const {
    const mu::Node* src = rig_->At(node).src;
    return src != nullptr && !rig_->At(node).iconOnly && !src->meshRenderers.empty();
}

bool PartModel::HasRenderer(int node) const {
    const mu::Node* src = rig_->At(node).src;
    return src != nullptr && !rig_->At(node).iconOnly && (!src->meshRenderers.empty() || !src->skinnedRenderers.empty());
}

int PartModel::FindMeshRenderer(const std::string& name) const {
    for (int n : ModelNodes())
        if (rig_->At(n).name == name && HasMeshRenderer(n)) return n;
    return -1;
}

int PartModel::FindLayer(int layer) const {
    for (int n : ModelNodes()) {
        const mu::Node* src = rig_->At(n).src;
        if (src != nullptr && src->layer == layer) return n;
    }
    return -1;
}

namespace {
bool Contains(const mu::Node& root, const mu::Node* n) {
    if (&root == n) return true;
    for (const mu::Node& c : root.children)
        if (Contains(c, n)) return true;
    return false;
}
}  // namespace

std::vector<std::string> PartModel::MaterialNames(int node) const {
    std::vector<std::string> names;
    const mu::Node* src = rig_->At(node).src;
    if (src == nullptr || !prototype_) return names;
    std::vector<int32_t> slots;
    for (const auto& r : src->meshRenderers) slots.insert(slots.end(), r.materialSlots.begin(), r.materialSlots.end());
    for (const auto& r : src->skinnedRenderers) slots.insert(slots.end(), r.materialSlots.begin(), r.materialSlots.end());
    for (const auto& model : prototype_->models) {
        if (!Contains(model->root, src)) continue;
        for (int32_t id : slots)
            if (id >= 0 && static_cast<size_t>(id) < model->materials.size()) names.push_back(model->materials[static_cast<size_t>(id)].name);
        break;
    }
    return names;
}

LampState* PartModel::Lamp(int node) {
    if (node < 0) return nullptr;
    for (LampState& l : visuals_.lamps)
        if (l.node == node) return &l;
    const mu::Node* src = rig_->At(node).src;
    if (src == nullptr || rig_->At(node).iconOnly || src->lights.empty()) return nullptr;
    const mu::LightChunk& c = src->lights.front();  // GetComponent<Light>()
    LampState l;
    l.node = node;
    l.type = c.type;
    l.intensity = c.intensity;
    l.range = c.range;
    l.spotAngle = c.spotAngle;
    l.color = Color{c.color[0], c.color[1], c.color[2], c.color[3]};
    visuals_.lamps.push_back(l);
    return &visuals_.lamps.back();
}

}  // namespace ksp
