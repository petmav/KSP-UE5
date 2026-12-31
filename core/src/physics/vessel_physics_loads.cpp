// WP-20c: the structural layer of VesselPhysics (see ksp/physics/vessel_physics.hpp and ksp/physics/structure_graph.hpp): autostrut
// cycling, the load model of a binding, the per-step load solve and the capacity check, and Rebind. Engine glue in double; the KSP rules
// it applies (PartJoint capacities, OnJointBreak, CycleAutoStrut timing) carry their C# citations.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <unordered_map>

#include "ksp/core/cheat_options.hpp"
#include "ksp/core/log.hpp"
#include "ksp/modules/module_structural.hpp"
#include "ksp/physics/vessel_physics.hpp"
#include "ksp/unity/quaternion_native.hpp"
#include "vessel_physics_internal.hpp"

namespace ksp::physics {

using detail::Cross;
using detail::Mat3;

namespace {
double MsSince(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}
uint8_t FullMask(const PartJointSpec& j) { return static_cast<uint8_t>((1u << j.internalJoints) - 1u); }
}  // namespace

// ===================================================================================== autostruts

// Part.cs:8065 SecureAutoStruts for every part of the vessel (one round): the anchors from the current tree and rb.masses, the cache of
// GetMassivePart keyed by the physics step count when the timing is KSP's (a delay of at least one step)
void VesselPhysics::SecureAutoStruts() {
    autoStrutCountdown_ = 0;
    ReleaseAutoStruts();
    if (vessel_ == nullptr) return;
    const double fixedTime = static_cast<double>(world_->StepCount());
    const std::vector<PartJointSpec> autos =
        BuildAutoStruts(*vessel_, options_.jointGlobals, VesselFrameTransforms(), options_.autoStrutDelaySteps > 0 ? &fixedTime : nullptr);
    for (const PartJointSpec& j : autos) {
        if (index_.Find(j.hostBody) < 0 || index_.Find(j.targetBody) < 0) continue;  // both ends in this binding
        joints_.push_back(j);
        cut_.push_back(false);
        subAlive_.push_back(FullMask(j));
    }
    structureDirty_ = true;
    jointLoads_.assign(joints_.size(), JointLoad{});
    if (!autos.empty()) RebuildWelds();
}

// Part.cs:8217 ReleaseAutoStruts (every part's autostrut PartJoints destroyed)
void VesselPhysics::ReleaseAutoStruts() {
    if (joints_.size() == autoStrutBegin_) return;
    joints_.resize(autoStrutBegin_);
    cut_.resize(autoStrutBegin_);
    subAlive_.resize(autoStrutBegin_);
    jointLoads_.assign(joints_.size(), JointLoad{});
    structureDirty_ = true;
    RebuildWelds();
}

// Part.cs:8043 CycleAutoStrut: release now, secure after WaitForFixedUpdate; a cycle already waiting is not restarted (autoStrutCycling)
void VesselPhysics::CycleAutoStruts() {
    if (autoStrutCountdown_ > 0) return;
    ReleaseAutoStruts();
    if (options_.autoStrutDelaySteps <= 0) SecureAutoStruts();
    else autoStrutCountdown_ = options_.autoStrutDelaySteps;
}

size_t VesselPhysics::AutoStrutJointCount() const { return joints_.size() - autoStrutBegin_; }

// PhysX removed the broken ConfigurableJoints (Unity destroys a Joint after OnJointBreak); a PartJoint left without any is no joint
void VesselPhysics::DestroySubJoints(size_t joint, uint8_t mask) {
    if (joint >= joints_.size()) return;
    subAlive_[joint] = static_cast<uint8_t>(subAlive_[joint] & ~mask);
    structureDirty_ = true;
    if (subAlive_[joint] != 0 || cut_[joint]) return;
    if (joints_[joint].kind == JointKind::Attach) {
        Cut({joints_[joint].child});
    } else {
        cut_[joint] = true;
        RebuildWelds();
    }
}

// ===================================================================================== the load model

// the factor frame: the clusters' creation frame (body axes = physics axes then), positions relative to the first body's origin there
double VesselPhysics::NodeMass(int node) const {
    const int sv = servoOfNode_[static_cast<size_t>(node)];
    return sv < 0 ? static_cast<double>(parts_[static_cast<size_t>(partOfNode_[static_cast<size_t>(node)])]->rbMass)
                  : static_cast<double>(servos_[static_cast<size_t>(sv)].mass);
}

Vector3d VesselPhysics::NodeLocalCom(int node) const {
    const int sv = servoOfNode_[static_cast<size_t>(node)];
    return sv < 0 ? parts_[static_cast<size_t>(partOfNode_[static_cast<size_t>(node)])]->localCom : servos_[static_cast<size_t>(sv)].localCom;
}

Vector3d VesselPhysics::FactorFrameOrigin() const {
    for (const ClusterRec& c : clusters_)
        if (c.body != kInvalidBody) return c.origin0;
    return {};
}

// The nodes (parts with a Rigidbody in a cluster with a body), every live sub-joint as an element at its anchor (the child part's
// reference pose, factor frame), the tree edges of the attach joints with their JointSplit and the children-first order, and for the
// graph solve the ground supports and the factorisation.
void VesselPhysics::BuildLoadModel(const std::vector<int>& supports) {
    const auto t0 = std::chrono::steady_clock::now();
    const size_t n = parts_.size();
    const Vector3d O = FactorFrameOrigin();
    nodeOfPart_.assign(n, -1);
    partOfNode_.clear();
    nodeCom0_.clear();
    nodeCluster_.clear();
    std::vector<double> nodeMass;
    clusterNodes_.assign(clusters_.size(), std::vector<int>{});
    for (size_t i = 0; i < n; ++i) {
        const PartRec& r = *parts_[i];
        if (!r.rb || clusters_[static_cast<size_t>(r.cluster)].body == kInvalidBody) continue;
        nodeOfPart_[i] = static_cast<int>(partOfNode_.size());
        clusterNodes_[static_cast<size_t>(r.cluster)].push_back(static_cast<int>(partOfNode_.size()));
        partOfNode_.push_back(static_cast<int>(i));
        nodeCom0_.push_back(r.com0 - O);
        nodeCluster_.push_back(r.cluster);
        nodeMass.push_back(static_cast<double>(r.rbMass));
    }
    for (size_t i = 0; i < n; ++i)
        if (!parts_[i]->rb && parts_[i]->owner >= 0) nodeOfPart_[i] = nodeOfPart_[static_cast<size_t>(parts_[i]->owner)];
    // WP-52b: every servo body is a node of its own (after the part nodes; partOfNode_ holds its part, servoOfNode_ the servo). The servo
    // joint is no element: its impulse is an external force on both of its nodes (ComputeLoads), so each side balances by itself.
    servoOfNode_.assign(partOfNode_.size(), -1);
    nodeOfServo_.assign(servos_.size(), -1);
    for (size_t s = 0; s < servos_.size(); ++s) {
        const ServoRec& sr = servos_[s];
        if (clusters_[static_cast<size_t>(sr.cluster)].body == kInvalidBody) continue;
        nodeOfServo_[s] = static_cast<int>(partOfNode_.size());
        clusterNodes_[static_cast<size_t>(sr.cluster)].push_back(static_cast<int>(partOfNode_.size()));
        partOfNode_.push_back(sr.part);
        servoOfNode_.push_back(static_cast<int>(s));
        nodeCom0_.push_back(sr.com0 - O);
        nodeCluster_.push_back(sr.cluster);
        nodeMass.push_back(static_cast<double>(sr.mass));
    }
    const size_t nn = partOfNode_.size();
    const size_t J = joints_.size();
    centroid0_.assign(J, Vector3d());
    anchor0_.assign(J, std::array<Vector3d, 3>{});
    splits_.assign(J, JointSplit{});
    splitSub_.assign(J, std::array<int, 3>{-1, -1, -1});
    jointHostCluster_.assign(J, -1);
    treeParentNode_.assign(nn, -1);
    treeParentJoint_.assign(nn, -1);
    elements_.clear();
    const double kl = options_.kLinear;
    for (size_t j = 0; j < J; ++j) {
        const PartJointSpec& js = joints_[j];
        if (cut_[j] || subAlive_[j] == 0 || PivotIndex(j) >= 0) continue;  // WP-FIX-25: a free pivot is no element, as a servo joint
        const int ia = index_.Find(js.targetBody), ib = index_.Find(js.hostBody), ic = index_.Find(js.child);
        if (ia < 0 || ib < 0 || ic < 0) continue;
        int a = nodeOfPart_[static_cast<size_t>(ia)], b = nodeOfPart_[static_cast<size_t>(ib)];
        bool atHost = false;  // WP-52b: the end that is a servo body is that body's node (the PartJoint's Rigidbody is servoRb)
        const int sv = JointEndServo(js, atHost);
        if (sv >= 0) (atHost ? b : a) = nodeOfServo_[static_cast<size_t>(sv)];
        if (a < 0 || b < 0 || a == b) continue;
        jointHostCluster_[j] = nodeCluster_[static_cast<size_t>(b)];
        // PartJoint.SetJointLimits (PartJoint.cs:359): the angular drives are locked (+inf) when rigid || forceRigid
        const double ka = (js.rigid || js.forceRigid) ? kl : static_cast<double>(js.stiffness);
        const PartRec& cr = *parts_[static_cast<size_t>(ic)];
        std::vector<Vector3d> anchors;
        std::vector<int> subs;
        for (int s = 0; s < js.internalJoints; ++s) {
            anchor0_[j][static_cast<size_t>(s)] = cr.pos0 + cr.rot0 * Vector3d(js.anchors[static_cast<size_t>(s)]) - O;
            if (!(subAlive_[j] & (1u << s))) continue;
            anchors.push_back(anchor0_[j][static_cast<size_t>(s)]);
            subs.push_back(s);
        }
        Vector3d c;
        for (const Vector3d& p : anchors) c += p;
        c = c * (1.0 / static_cast<double>(anchors.size()));
        centroid0_[j] = c;
        std::vector<Vector3d> rel;
        for (size_t k = 0; k < anchors.size(); ++k) {
            StructElement e;
            e.a = a;
            e.b = b;
            e.anchor = anchors[k];
            e.kLinear = kl;
            e.kAngular = ka;
            e.joint = static_cast<int>(j);
            e.sub = subs[k];
            elements_.push_back(e);
            rel.push_back(anchors[k] - c);
            splitSub_[j][k] = subs[k];
        }
        if (js.kind == JointKind::Attach && treeParentNode_[static_cast<size_t>(b)] < 0) {
            treeParentNode_[static_cast<size_t>(b)] = a;
            treeParentJoint_[static_cast<size_t>(b)] = static_cast<int>(j);
            splits_[j].Setup(rel, std::vector<double>(rel.size(), kl), std::vector<double>(rel.size(), ka));
        }
    }
    if (modelGraph_ && options_.solverIterations > 0 && stepDt_ > 0.0f) {  // WP-FIX-18: the joints as PhysX's sweeps leave them
        std::vector<Mat3> inverse(nn);
        std::vector<uint8_t> valid(nn, 0);
        for (size_t k = 0; k < nn; ++k) {
            const int sv = servoOfNode_[k];
            const Mat3& own = sv < 0 ? parts_[static_cast<size_t>(partOfNode_[k])]->ownBody : servos_[static_cast<size_t>(sv)].ownBody;
            valid[k] = InvertTensor(own.m, inverse[k].m) && nodeMass[k] > 0.0 ? 1 : 0;
        }
        for (StructElement& e : elements_) {
            const size_t a = static_cast<size_t>(e.a), b = static_cast<size_t>(e.b);
            if (!valid[a] || !valid[b]) continue;
            const SweptStiffness k = ComputeSweptStiffness(options_.solverIterations, static_cast<double>(stepDt_), nodeMass[a], inverse[a].m,
                                                           e.anchor - nodeCom0_[a], nodeMass[b], inverse[b].m, e.anchor - nodeCom0_[b]);
            e.kLinear = 1.0 / (1.0 / e.kLinear + 1.0 / k.linear);
            e.kAngular = 1.0 / (1.0 / e.kAngular + 1.0 / k.angular);
        }
    }
    modelDt_ = static_cast<double>(stepDt_);
    modelMass_ = nodeMass;
    treeOrder_ = TreeOrder(treeParentNode_);
    modelSupports_ = supports;
    structureDirty_ = false;
    if (modelGraph_) {
        for (int s : supports) {
            const int node = nodeOfPart_[static_cast<size_t>(s)];
            if (node < 0) continue;
            StructElement e;
            e.a = StructElement::kGround;
            e.b = node;
            e.anchor = nodeCom0_[static_cast<size_t>(node)];
            e.kLinear = kl;
            e.kAngular = options_.kSupportAngular;
            elements_.push_back(e);
        }
        if (!graph_.Build(nodeCom0_, nodeMass, elements_)) {
            log::Warning("VesselPhysics: the structural graph is not positive definite; the tree solve is used");
            modelGraph_ = false;
        }
        ++factorCount_;
        lastFactorMs_ = MsSince(t0);
    }
}

// whether a live strut / autostruts joins two different rigid bodies (the graph solve's reason in the Auto mode); kept until the joints change
bool VesselPhysics::StrutLinked() {
    if (strutLinkedValid_) return strutLinked_;
    strutLinked_ = false;
    for (size_t j = 0; j < joints_.size() && !strutLinked_; ++j) {
        const PartJointSpec& js = joints_[j];
        if (js.kind == JointKind::Attach || cut_[j] || subAlive_[j] == 0) continue;
        const int ia = index_.Find(js.targetBody), ib = index_.Find(js.hostBody);
        if (ia >= 0 && ib >= 0 && ia != ib && parts_[static_cast<size_t>(ia)]->rb && parts_[static_cast<size_t>(ib)]->rb) strutLinked_ = true;
    }
    strutLinkedValid_ = true;
    return strutLinked_;
}

// WP-FIX-18: the swept stiffnesses follow the masses, a factorisation costs as much as many solves: built again when a node has gained or lost
// a tenth of the mass it was built with (a tank that empties to a ninth: about twenty times)
bool VesselPhysics::SweptMassesMoved() const {
    for (size_t k = 0; k < modelMass_.size(); ++k) {
        const double m = NodeMass(static_cast<int>(k));
        if (m > 1.1 * modelMass_[k] || m < 0.9 * modelMass_[k]) return true;
    }
    return false;
}

// The loads of the last step and the capacity check (PartJoint.cs:340-341: each ConfigurableJoint breaks on its own force / torque). The
// demands are formed directly in each cluster's body frame, which is the factor frame (the body axes were the physics axes at creation).
void VesselPhysics::ComputeLoads() {
    const auto t0 = std::chrono::steady_clock::now();
    maxRatio_ = 0.0f;
    maxRatioJoint_ = -1;
    const double dt = static_cast<double>(stepDt_);
    const double inv = 1.0 / dt;
    const size_t n = parts_.size();
    // ---- the ground supports: parts (their RigidBodyPart) whose colliders touched static geometry during the step, and clamps
    std::vector<int>& supports = scratchSupports_;
    supports.clear();
    for (const PhysicsWorld::StaticContact& sc : world_->StaticContacts()) {
        int cl = -1;
        for (size_t c = 0; c < clusters_.size() && cl < 0; ++c)
            if (clusters_[c].body == sc.body) cl = static_cast<int>(c);
        if (cl < 0 || sc.subShapeUserData >= n) continue;
        const PartRec& r = *parts_[sc.subShapeUserData];
        if (r.cluster != cl) continue;
        const int owner = r.rb ? static_cast<int>(sc.subShapeUserData) : r.owner;
        if (owner >= 0) supports.push_back(owner);
    }
    for (const auto& [i, clamp] : clamps_)  // a launch clamp's joint to the world (WP-UE-02)
        if (clamp->jointSet && parts_[static_cast<size_t>(i)]->owner >= 0) supports.push_back(parts_[static_cast<size_t>(i)]->owner);
    std::sort(supports.begin(), supports.end());
    supports.erase(std::unique(supports.begin(), supports.end()), supports.end());
    supportParts_ = supports;
    // ---- which solve
    if (structureDirty_) strutLinkedValid_ = false;
    bool graph = options_.loadSolve == LoadSolve::Graph;
    if (options_.loadSolve == LoadSolve::Auto) graph = supports.size() >= 2 || StrutLinked();
    if (structureDirty_ || graph != modelWantGraph_ || (graph && (supports != modelSupports_ || (options_.solverIterations > 0 && (dt != modelDt_ || SweptMassesMoved()))))) {
        modelWantGraph_ = graph;
        modelGraph_ = graph;
        BuildLoadModel(supports);
    }
    graph = modelGraph_;
    // ---- per cluster, body frame: the kinematics over the step and the residual (what neither the part forces nor the welds explain:
    // contacts, the gyroscopic term the solver omits, clamps)
    const size_t C = clusters_.size();
    kin_.resize(C);
    nodeF_.resize(partOfNode_.size());
    nodeM_.resize(partOfNode_.size());
    // WP-52b: the servo joints' impulses as external forces on their two nodes (the servo body's and the part's), physics frame, the moment
    // about each node's centre of mass; they enter F / M below, so neither cluster's residual holds them
    servoExtF_.assign(partOfNode_.size(), Vector3d());
    servoExtM_.assign(partOfNode_.size(), Vector3d());
    servoLoads_.assign(servos_.size(), ServoLoad{});
    for (size_t sv = 0; sv < servos_.size(); ++sv) {
        const ServoRec& s = servos_[sv];
        const int nb = nodeOfServo_[sv], na = nodeOfPart_[static_cast<size_t>(s.part)];
        if (s.joint == kInvalidConstraint || nb < 0 || na < 0) continue;
        Vector3d lin, ang;
        world_->GetConstraintImpulse(s.joint, lin, ang);
        const Vector3d f = lin * inv, t = ang * inv;
        const ClusterRec& B = clusters_[static_cast<size_t>(s.cluster)];
        const Vector3d p = B.origin + B.q * s.anchorBodyB;
        servoExtF_[static_cast<size_t>(nb)] += f;
        servoExtM_[static_cast<size_t>(nb)] += Cross(p - s.comNow, f) + t;
        servoExtF_[static_cast<size_t>(na)] -= f;
        servoExtM_[static_cast<size_t>(na)] -= Cross(p - parts_[static_cast<size_t>(s.part)]->comNow, f) + t;
        ServoLoad& L = servoLoads_[sv];  // what the servo body's side puts on the part: the reaction of the impulse on b
        L.valid = true;
        L.force = f * -1.0;
        L.moment = t * -1.0;
    }
    std::vector<std::pair<Vector3d, Vector3d>> pivotLoads(pivots_.size());  // WP-FIX-25: the free pivots the same way
    for (size_t k = 0; k < pivots_.size(); ++k) {
        const PivotRec& p = pivots_[k];
        const PartJointSpec& js = joints_[p.joint];
        const int ib = index_.Find(js.hostBody), ia = index_.Find(js.targetBody);
        const int nb = nodeOfPart_[static_cast<size_t>(ib)], na = nodeOfPart_[static_cast<size_t>(ia)];
        if (p.id == kInvalidConstraint || nb < 0 || na < 0) continue;
        Vector3d lin, ang;
        world_->GetConstraintImpulse(p.id, lin, ang);
        const Vector3d f = lin * inv, t = ang * inv;
        const ClusterRec& B = clusters_[static_cast<size_t>(p.b)];
        const Vector3d at = B.origin + B.q * p.anchorBodyB;
        servoExtF_[static_cast<size_t>(nb)] += f;
        servoExtM_[static_cast<size_t>(nb)] += Cross(at - parts_[static_cast<size_t>(ib)]->comNow, f) + t;
        servoExtF_[static_cast<size_t>(na)] -= f;
        servoExtM_[static_cast<size_t>(na)] -= Cross(at - parts_[static_cast<size_t>(ia)]->comNow, f) + t;
        pivotLoads[k] = {f, t};
    }
    for (size_t c = 0; c < C; ++c) {
        const ClusterRec& cl = clusters_[c];
        ClusterKin& k = kin_[c];
        if (cl.body == kInvalidBody) continue;
        k.qi = QuaternionD::Inverse(cl.q);
        k.a = k.qi * ((cl.v - clusterVBefore_[c]) * inv);
        k.alpha = k.qi * ((cl.w - clusterWBefore_[c]) * inv);
        k.w = k.qi * cl.w;
        k.g = k.qi * stepAccel_;
        Vector3d F = k.g * cl.mass, M;
        for (int node : clusterNodes_[c]) {
            const size_t un = static_cast<size_t>(node);
            const int sv = servoOfNode_[un];
            // a part node: its RigidBodyPart's forces of the step; a servo node (WP-52b): the servo body's angular drag. Both: the servo joints.
            Vector3d f = servoExtF_[un], m = servoExtM_[un];
            if (sv < 0) {
                const size_t i = static_cast<size_t>(partOfNode_[un]);
                f += stepForce_[i];
                m += stepMoment_[i];
            } else {
                m += servos_[static_cast<size_t>(sv)].stepMoment;
            }
            const Vector3d fb = f.IsZero() ? Vector3d() : k.qi * f;
            const Vector3d mb = m.IsZero() ? Vector3d() : k.qi * m;
            nodeF_[un] = fb;
            nodeM_[un] = mb;
            F += fb;
            M += Cross(NodeLocalCom(node) - cl.comBody, fb) + mb;
        }
        k.resF = k.a * cl.mass - F;
        k.resM = cl.inertia * k.alpha + Cross(k.w, cl.inertia * k.w) - M;
    }
    for (const Weld& w : welds_) {  // the weld impulse applies to b, its opposite to a (PhysicsWorld::GetConstraintImpulse)
        Vector3d lin, ang;
        world_->GetConstraintImpulse(w.id, lin, ang);
        const Vector3d f = lin * inv, t = ang * inv;
        const ClusterRec& A = clusters_[static_cast<size_t>(w.a)];
        const ClusterRec& B = clusters_[static_cast<size_t>(w.b)];
        const Vector3d p = A.origin + A.q * w.pointBodyA;
        ClusterKin& ka = kin_[static_cast<size_t>(w.a)];
        ClusterKin& kb = kin_[static_cast<size_t>(w.b)];
        kb.resF -= kb.qi * f;
        kb.resM -= kb.qi * (Cross(p - B.com, f) + t);
        ka.resF += ka.qi * f;
        ka.resM += ka.qi * (Cross(p - A.com, f) + t);
    }
    // ---- node demands, the residual shared out: in the graph solve the ground supports carry it where the cluster touches static
    // geometry; otherwise the supporting parts take equal shares and a common couple (tree solve), or every part its mass share and a
    // common couple (no support: a body force)
    const size_t nn = partOfNode_.size();
    demand_.resize(nn);
    nodeSupport_.assign(nn, 0);
    for (int s : supports) {
        const int node = nodeOfPart_[static_cast<size_t>(s)];
        if (node >= 0) nodeSupport_[static_cast<size_t>(node)] = 1;
    }
    for (size_t c = 0; c < C; ++c) {
        const ClusterRec& cl = clusters_[c];
        const std::vector<int>& members = clusterNodes_[c];
        if (cl.body == kInvalidBody || members.empty()) continue;
        const ClusterKin& k = kin_[c];
        int touching = 0;
        for (int node : members) {
            const int sv = servoOfNode_[static_cast<size_t>(node)];
            const double mass = NodeMass(node);
            const Mat3& own = sv < 0 ? parts_[static_cast<size_t>(partOfNode_[static_cast<size_t>(node)])]->ownBody : servos_[static_cast<size_t>(sv)].ownBody;
            demand_[static_cast<size_t>(node)] = RigidPartDemand(mass, NodeLocalCom(node), own.m, cl.comBody, k.a, k.alpha, k.w, k.g,
                                                                 nodeF_[static_cast<size_t>(node)], nodeM_[static_cast<size_t>(node)]);
            touching += nodeSupport_[static_cast<size_t>(node)];
        }
        if (touching > 0 && graph) continue;  // the ground elements carry the residual
        const int shares = touching > 0 ? touching : static_cast<int>(members.size());
        Vector3d mf;
        for (int node : members) {
            if (touching > 0 && !nodeSupport_[static_cast<size_t>(node)]) continue;
            const double w = touching > 0 ? 1.0 / static_cast<double>(shares) : NodeMass(node) / cl.mass;
            const Vector3d cf = k.resF * w;
            demand_[static_cast<size_t>(node)].force -= cf;
            mf += Cross(NodeLocalCom(node) - cl.comBody, cf);
        }
        const Vector3d couple = (k.resM - mf) * (1.0 / static_cast<double>(shares));
        for (int node : members)
            if (touching == 0 || nodeSupport_[static_cast<size_t>(node)]) demand_[static_cast<size_t>(node)].moment -= couple;
    }
    // ---- solve
    const size_t J = joints_.size();
    subLoads_.resize(J);  // every solved joint's live sub-joints are written below; the rest is not read
    jointLoads_.resize(J);
    solved_.assign(J, 0);
    if (graph) {
        graph_.Solve(demand_, elementLoads_);
        for (size_t e = 0; e < elements_.size(); ++e) {
            const StructElement& el = elements_[e];
            if (el.joint < 0) continue;
            subLoads_[static_cast<size_t>(el.joint)][static_cast<size_t>(el.sub)] = elementLoads_[e];
            solved_[static_cast<size_t>(el.joint)] = 1;
        }
        lastSolve_ = LoadSolve::Graph;
    } else {
        TreeSolveOrdered(treeOrder_, treeParentNode_, treeParentJoint_, nodeCom0_, demand_, centroid0_, resultants_, &treeScratch_);
        std::array<ElementLoad, 3> tmp{};
        for (size_t k = 0; k < nn; ++k) {
            const int j = treeParentJoint_[k];
            if (j < 0) continue;
            const JointSplit& sp = splits_[static_cast<size_t>(j)];
            sp.Apply(resultants_[static_cast<size_t>(j)].force, resultants_[static_cast<size_t>(j)].moment, tmp.data());
            for (size_t e = 0; e < sp.Count(); ++e)
                subLoads_[static_cast<size_t>(j)][static_cast<size_t>(splitSub_[static_cast<size_t>(j)][e])] = tmp[e];
            solved_[static_cast<size_t>(j)] = 1;
        }
        lastSolve_ = LoadSolve::Tree;
    }
    // ---- per joint: resultant (physics frame), the largest sub-joint loads and the capacity (PhysX: force > breakForce || torque >
    // breakTorque on each ConfigurableJoint; autostruts / struts have +inf limits, CheatOptions.UnbreakableJoints makes all unbreakable)
    for (size_t j = 0; j < J; ++j) {
        JointLoad& L = jointLoads_[j];
        L = JointLoad{};
        if (!solved_[j]) continue;
        const PartJointSpec& js = joints_[j];
        L.valid = true;
        const ClusterRec& hc = clusters_[static_cast<size_t>(jointHostCluster_[j])];
        const bool breakable = options_.breakJoints && !options_.unbreakableJoints && !CheatOptions::UnbreakableJoints && js.kind == JointKind::Attach;
        JointBreak br;
        br.joint = j;
        Vector3d F, M;
        for (int s = 0; s < js.internalJoints; ++s) {
            if (!(subAlive_[j] & (1u << s))) continue;
            const ElementLoad& el = subLoads_[j][static_cast<size_t>(s)];
            F += el.force;
            M += el.torque + Cross(anchor0_[j][static_cast<size_t>(s)] - centroid0_[j], el.force);
            const float f = static_cast<float>(el.force.magnitude());
            const float t = static_cast<float>(el.torque.magnitude());
            L.maxForce = std::max(L.maxForce, f);
            L.maxTorque = std::max(L.maxTorque, t);
            const float ratio = std::max(f / js.breakForce, t / js.breakTorque);
            if (ratio > L.ratio) {
                L.ratio = ratio;
                L.critical = s;
            }
            if (breakable && (f > js.breakForce || t > js.breakTorque)) {
                br.mask = static_cast<uint8_t>(br.mask | (1u << s));
                if (std::max(f / js.breakForce, t / js.breakTorque) >= std::max(br.force / js.breakForce, br.torque / js.breakTorque)) {
                    br.force = f;
                    br.torque = t;
                }
            }
        }
        L.force = hc.q * F;
        L.moment = hc.q * M;
        if (L.ratio > maxRatio_) {
            maxRatio_ = L.ratio;
            maxRatioJoint_ = static_cast<int>(j);
        }
        if (br.mask != 0) breaks_.push_back(br);
    }
    for (size_t k = 0; k < pivots_.size(); ++k) {  // WP-FIX-25
        if (pivots_[k].id == kInvalidConstraint) continue;
        const PartJointSpec& js = joints_[pivots_[k].joint];
        JointLoad& L = jointLoads_[pivots_[k].joint];
        L.valid = true;
        L.force = pivotLoads[k].first;
        L.moment = pivotLoads[k].second;
        L.maxForce = static_cast<float>(L.force.magnitude());
        L.maxTorque = static_cast<float>(L.moment.magnitude());
        L.ratio = std::max(L.maxForce / js.breakForce, L.maxTorque / js.breakTorque) / pivots_[k].spec.breakFactor;
        L.critical = 0;
        if (L.ratio > maxRatio_) {
            maxRatio_ = L.ratio;
            maxRatioJoint_ = static_cast<int>(pivots_[k].joint);
        }
        if (L.ratio > 1.0f && options_.breakJoints && !options_.unbreakableJoints && !CheatOptions::UnbreakableJoints)
            breaks_.push_back({pivots_[k].joint, 1, L.maxForce, L.maxTorque});
    }
    lastSolveMs_ = MsSince(t0);
}

// ===================================================================================== Rebind

std::vector<std::unique_ptr<VesselPhysics>> VesselPhysics::Rebind(PhysicsWorld& world, const std::vector<VesselPhysics*>& sources,
                                                                  const std::vector<Vessel*>& targets, const VesselPhysicsOptions& options,
                                                                  const std::vector<Joined>& joined) {
    std::unordered_map<const Part*, PartPhysicsState> byPart;
    for (VesselPhysics* s : sources)
        for (size_t i = 0; i < s->parts_.size(); ++i)
            if (std::find(s->repose_.begin(), s->repose_.end(), s->parts_[i]->part) == s->repose_.end()) byPart[s->parts_[i]->part] = s->StateAt(static_cast<int>(i));
    for (const Joined& j : joined) {
        const auto child = byPart.find(j.child), parent = byPart.find(j.parent);
        if (child == byPart.end() || parent == byPart.end()) continue;
        const PartPhysicsState c = child->second, p = parent->second;
        const QuaternionD toParent = p.rotation * QuaternionD::Inverse(QuaternionD(UnityNative::TransformRotation(j.parent->fields.orgRot)));
        const Vector3d place = p.position + toParent * (Vector3d(j.child->fields.orgPos) - Vector3d(j.parent->fields.orgPos));
        const QuaternionD turn = toParent * QuaternionD(UnityNative::TransformRotation(j.child->fields.orgRot)) * QuaternionD::Inverse(c.rotation);
        Vector3d back;
        if (j.pulled && j.to != nullptr) {  // the common centre of mass stays where it is
            double mFrom = 0.0, mTo = 0.0;
            Vector3d moment;
            for (size_t k = 0; k < j.from->ClusterCount(); ++k) {
                mFrom += j.from->ClusterMass(k);
                moment += j.from->ClusterCenterOfMass(k) * j.from->ClusterMass(k);
            }
            for (size_t k = 0; k < j.to->ClusterCount(); ++k) mTo += j.to->ClusterMass(k);
            const Vector3d com = moment * (1.0 / mFrom);
            back = (place + turn * (com - c.position) - com) * (mFrom / (mFrom + mTo));
        }
        for (const auto& b : j.from->parts_) {
            PartPhysicsState& s = byPart.at(b->part);
            s.position = place + turn * (s.position - c.position) - back;
            s.centerOfMass = place + turn * (s.centerOfMass - c.position) - back;
            s.rotation = turn * s.rotation;
        }
        if (j.to != nullptr)
            for (const auto& b : j.to->parts_) {
                PartPhysicsState& s = byPart.at(b->part);
                s.position = s.position - back;
                s.centerOfMass = s.centerOfMass - back;
            }
    }
    std::vector<std::unique_ptr<VesselPhysics>> out;
    for (Vessel* v : targets) {
        if (v == nullptr || v->parts.empty()) continue;
        // a part of v with a known state: the root if known, else the first known part in vessel order
        const Part* ref = nullptr;
        if (v->rootPart != nullptr && byPart.count(v->rootPart) != 0) ref = v->rootPart;
        for (size_t i = 0; ref == nullptr && i < v->parts.size(); ++i)
            if (byPart.count(v->parts[i]) != 0) ref = v->parts[i];
        if (ref == nullptr) continue;
        const PartPhysicsState& rs = byPart.at(ref);
        // the vessel transform from the reference part's pose and its pristine coordinates (orgPos / orgRot: Vessel.SetPosition rules)
        const QuaternionD rot = rs.rotation * QuaternionD::Inverse(QuaternionD(UnityNative::TransformRotation(ref->fields.orgRot)));
        const Vector3d origin = rs.position - rot * Vector3d(ref->fields.orgPos);
        std::vector<PartPhysicsState> states(v->parts.size());
        for (size_t i = 0; i < v->parts.size(); ++i) {
            const Part* p = v->parts[i];
            const auto it = byPart.find(p);
            if (it != byPart.end()) {
                states[i] = it->second;
                continue;
            }
            PartTransform t;
            t.position = p->fields.orgPos;
            t.rotation = UnityNative::TransformRotation(p->fields.orgRot);
            t.localScale = p->partTransform.localScale;
            PartPhysicsState& s = states[i];
            s.position = origin + rot * Vector3d(t.position);
            s.rotation = rot * QuaternionD(t.rotation);
            s.centerOfMass = origin + rot * Vector3d(t.TransformPoint(p->fields.CoMOffset));
            s.angularVelocity = rs.angularVelocity;  // the reference part's rigid motion
            s.velocity = rs.velocity + Cross(rs.angularVelocity, s.centerOfMass - rs.centerOfMass);
        }
        auto b = std::make_unique<VesselPhysics>(world, *v, states, options);
        if (!sources.empty()) {
            b->frameOriginWorld = sources.front()->frameOriginWorld;
            b->floatOrigin = sources.front()->floatOrigin;
        }
        b->SyncPartTransforms();
        out.push_back(std::move(b));
    }
    return out;
}

}  // namespace ksp::physics
