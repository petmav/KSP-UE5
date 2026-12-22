// WP-UE-04c: see ksp/ui/orbit_targeter.hpp. The view-model half of OrbitTargeter.cs; the live half is orbit_targeter_host.cpp.
#include "ksp/ui/orbit_targeter.hpp"

#include <cmath>

#include "ksp/career/format.hpp"
#include "ksp/dotnet/math.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/unity/vector.hpp"
#include "ksp/util/ksp_util.hpp"

namespace ksp::ui {

namespace {

constexpr double kPi = 3.141592653589793;

std::string Time(double seconds) { return "T " + KSPUtil::PrintTime(seconds, 3, true); }

// OrbitTargeter.cs:810 UpdateISectMarkers
void Intersect(const TargetMarkerInput& in, int num, double evpUT, double evp, std::vector<TargetMarker>& out) {
    if (!in.ref->TAWithinBounds(evp) || in.targetPatchIndexAtUT == nullptr) return;
    const int index = in.targetPatchIndexAtUT(in.targetSolverContext, evpUT);
    if (index < 0) return;
    const Vector3d rel1 = in.ref->RelativePositionAtUT(evpUT), rel2 = in.target->RelativePositionAtUT(evpUT);
    const Vector3d vel1 = in.ref->OrbitalVelocityAtUT(evpUT), vel2 = in.target->OrbitalVelocityAtUT(evpUT);
    // PatchRendering.cs:654 returns a Vector3 of the scaled-space point
    const Vector3d point = in.render->LocalPointFromTA(evp, evpUT);
    const Vector3d scaled1(in.scaled.ToScaled(point).ToVector3f());
    const Vector3d position2 = in.target->PositionAtUT(evpUT);
    const Vector3d scaled2 = in.scaled.ToScaled(position2);
    const Vector3d cb = in.scaled.ToScaled(in.render->RefBodyPosition());
    TargetMarker own;
    own.kind = num == 1 ? TargetMarkerKind::Intersect1Own : TargetMarkerKind::Intersect2Own;
    own.pos = point;
    own.separation = (rel1 - rel2).magnitude() / 1000.0;
    own.relSpeed = (vel1 - vel2).magnitude();
    own.angle = dotnet::Math::Acos(Vector3d::Dot((scaled1 - cb).normalized(), (scaled2 - cb).normalized()));
    own.ut = evpUT;
    // ISectMarker.OnUpdateCaption, OrbitTargeter.cs:188
    own.header = Localizer::Format("#autoLOC_197834", {std::to_string(num)});
    own.line1 = Localizer::Format("#autoLOC_197835", {career::FormatNumber(own.separation, "N1")});
    own.line2 = own.angle < 0.1 ? Localizer::Format("#autoLOC_7001350", {career::FormatNumber(own.relSpeed, "N1")}) : std::string();
    own.line3 = Time(in.now - evpUT);
    TargetMarker tgt;
    tgt.kind = num == 1 ? TargetMarkerKind::Intersect1Target : TargetMarkerKind::Intersect2Target;
    tgt.pos = position2;
    tgt.pos2 = in.targetRenderBody(in.targetSolverContext, index);
    tgt.line = true;
    tgt.ut = evpUT;
    tgt.header = Localizer::Format("#autoLOC_197832", {std::to_string(num)});
    out.push_back(std::move(own));
    out.push_back(std::move(tgt));
}

}  // namespace

// ScaledSpace.cs:120 LocalToScaledSpace
Vector3d ScaledSpaceFrame::ToScaled(const Vector3d& p) const {
    const float inverse = f32store(1.0 / fx(scaleFactor));
    return (p - totalOffset) * static_cast<double>(inverse);
}

// OrbitTargeter.cs:858 UpdateNodesAndVectors
void UpdateTargetMarkers(const TargetMarkerInput& in, std::vector<TargetMarker>& out) {
    out.clear();
    const bool sameBody = in.ref->ReferenceBodyId() == in.target->ReferenceBodyId();
    if (sameBody) {
        const Vector3d normal1 = in.ref->OrbitNormal();
        const Vector3d normal2 = in.target->OrbitNormal();
        const Vector3d line = Vector3d::Cross(normal2, normal1).normalized();
        // Vector3.Dot of the two normals converted to float; 57.295780181884766 is a float constant widened
        const double inclination =
            dotnet::Math::Acos(fx(Vector3f::Dot(normal2.normalized().ToVector3f(), normal1.normalized().ToVector3f()))) * 57.295780181884766;
        const double ta1 = in.ref->TrueAnomalyOfZupVector(line);
        const double ta2 = in.target->TrueAnomalyOfZupVector(line);
        auto node = [&](TargetMarkerKind kind, double tA1, double tA2, bool ascending) {
            if (!in.ref->TAWithinBounds(tA1) || !in.target->TAWithinBounds(tA2)) return;
            TargetMarker m;
            m.kind = kind;
            m.pos = in.render->LocalPointFromTA(tA1, in.ref->StartUT() + in.ref->DTForTrueAnomaly(tA1));
            const Vector3d offset = line.xzy().normalized() * in.target->RadiusAtTrueAnomaly(tA2);
            m.pos2 = ascending ? in.target->BodyPosition() + offset : in.target->BodyPosition() - offset;
            m.line = true;
            m.relativeInclination = inclination;
            // AnDnMarker.OnUpdateCaption, OrbitTargeter.cs:152
            m.header = ascending ? Localizer::Format("#autoLOC_6002405", {career::FormatNumber(inclination, "0.0")})
                                 : Localizer::Format("#autoLOC_6002406", {career::FormatNumber(0.0 - inclination, "0.0")});
            out.push_back(std::move(m));
        };
        node(TargetMarkerKind::AscendingNode, ta1, ta2, true);
        node(TargetMarkerKind::DescendingNode, std::fmod(ta1 + kPi, kPi * 2.0), std::fmod(ta2 + kPi, kPi * 2.0), false);  // std-math-ok: C# % on doubles is the exact IEEE fmod
    }
    if (in.targetIsVessel && sameBody && in.ref->PeApIntersects(*in.target, 10000.0)) {
        double ffp = 0.0, ffs = 0.0, sfp = 0.0, sfs = 0.0;
        const int count = in.ref->FindClosestPoints(*in.target, ffp, ffs, sfp, sfs);
        double a = in.ref->StartUT() + in.ref->DTForTrueAnomaly(ffp);
        double b = in.ref->StartUT() + in.ref->DTForTrueAnomaly(sfp);
        if (a > b) {
            std::swap(a, b);
            std::swap(ffp, sfp);
            std::swap(ffs, sfs);
        }
        Intersect(in, 1, a, ffp, out);
        if (count > 1) Intersect(in, 2, b, sfp, out);
    }
    if (in.targetIsBody && !in.encountersTarget && in.ref->ClosestTgtApprUT() != 0.0) {
        const double ut = in.ref->ClosestTgtApprUT();
        const Vector3d rel1 = in.ref->RelativePositionAtUT(ut), rel2 = in.target->RelativePositionAtUT(ut);
        TargetMarker own;
        own.kind = TargetMarkerKind::ApproachOwn;
        own.separation = (rel1 - rel2).magnitude() * 0.001;
        own.pos = in.render->LocalPointFromTA(in.ref->TrueAnomalyAtUT(ut), ut);
        own.ut = ut;
        // ClApprMarker.OnUpdateCaption, OrbitTargeter.cs:262
        own.header = Localizer::Format("#autoLOC_7001352");
        own.line1 = Localizer::Format("#autoLOC_197886", {career::FormatNumber(own.separation, "N1")});
        own.line2 = Time(in.now - ut);
        TargetMarker tgt;
        tgt.kind = TargetMarkerKind::ApproachTarget;
        tgt.pos = in.target->PositionAtUT(ut);
        tgt.ut = ut;
        tgt.header = Localizer::Format("#autoLOC_7001351");
        out.push_back(std::move(own));
        out.push_back(std::move(tgt));
    }
}

// OrbitTargeter.cs:611 FindPatch, :634 ReferencePatchSelect
PatchSelect ReferencePatchSelect(const PatchSelectInput& in) {
    PatchSelect out;
    const std::vector<int>& list = in.renderBodies;
    const int count = static_cast<int>(list.size());
    int num = in.flightPlan ? count - 1 : in.patchesAhead;
    int value = 0;
    if (in.flightPlan) value = in.lastNodePatchIndex < 0 ? 0 : (in.lastNodePatchIndex > count - 1 ? count - 1 : in.lastNodePatchIndex);
    auto at = [&list](int i) { return list.at(static_cast<size_t>(i)); };
    auto findPatch = [&](int start, int end, int refBody, int targetBody) {
        int result = start;
        int i = start;
        while (i >= end) {
            const bool isTarget = targetBody >= 0 && at(i) == targetBody;
            if (at(i) != refBody && !isTarget) {
                i--;
                continue;
            }
            result = i;
            if (isTarget && i > end) {
                result = i - 1;
                out.encountersTarget = true;
            }
            break;
        }
        return result;
    };
    if (in.hasTarget && in.targetBodyId >= 0) {
        const int body = in.targetBodyId;
        if (body == at(value)) {
            for (int i = value; i < num; i++) {
                if (body != at(i)) {
                    value = i;
                    break;
                }
            }
        }
        if (value > 0 && body == at(value - 1)) {
            int i = value - 1;
            while (i >= 0) {
                if (!(body != at(i))) {
                    i--;
                    continue;
                }
                num = i;
                break;
            }
        }
        while (num > value && body == at(num)) num--;
        out.index = findPatch(num, value, in.targetOrbitBodyId, body);
    } else if (in.hasTarget) {
        out.index = findPatch(num, value, in.targetOrbitBodyId, -1);
    } else {
        out.index = num;
    }
    return out;
}

}  // namespace ksp::ui
