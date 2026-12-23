// WP-FIX-18 experiment: the same vessel, from the same state, as KSP hands it to PhysX: one body per part (rb.mass, rb.inertiaTensor), every
// PartJoint sub-joint a ConfigurableJoint with a linear drive of PhysicsGlobals.JointForce (quasi rigid, PartJoint.cs:371-373) and an angular
// drive of PartJoint.stiffness (:378-383), no damper; the wheels' native law with its travel-limit row acting on the wheel part's own body.
// The solver is the projected Gauss-Seidel scheme of PhysX 4.1's PGS: `positionIterations` sweeps with the full error bias (geometricError / dt),
// one velocity iteration without the bias of the hard rows (implicit springs keep theirs). KSP runs 50 / 1 (PHYSICS-ENGINE-REVIEW.md 1.2, 7:
// read from the running game). Row order inside PhysX's island is not known: `order` 0 = wheel rows, joints as created; 1 = joints reversed,
// wheel rows last. A diagnostic: nothing of kspcore uses it.
#pragma once
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

#include "ksp/math/quaterniond.hpp"
#include "ksp/math/vector3d.hpp"

namespace wpfix18 {
using ksp::QuaternionD;
using ksp::Vector3d;

struct Mat3 {
    double m[3][3] = {};
    Vector3d operator*(const Vector3d& v) const {
        return Vector3d(m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z, m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z, m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z);
    }
};

struct Body {
    double mass = 0.0;
    Vector3d inertia;  // principal moments, body axes
    Vector3d com, v, w;
    QuaternionD q = QuaternionD::identity(), q0 = QuaternionD::identity();
    Vector3d force, moment;  // of the coming step
    double im = 0.0;
    Mat3 ii;
    void Prepare() {
        im = mass > 0.0 ? 1.0 / mass : 0.0;
        const Vector3d a[3] = {q * Vector3d(1, 0, 0), q * Vector3d(0, 1, 0), q * Vector3d(0, 0, 1)};
        const double k[3] = {1.0 / inertia.x, 1.0 / inertia.y, 1.0 / inertia.z};
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) {
                ii.m[r][c] = 0.0;
                for (int i = 0; i < 3; ++i) {
                    const double ar = r == 0 ? a[i].x : r == 1 ? a[i].y : a[i].z, ac = c == 0 ? a[i].x : c == 1 ? a[i].y : a[i].z;
                    ii.m[r][c] += k[i] * ar * ac;
                }
            }
    }
};

struct Joint {
    int a = -1, b = -1;       // host, target
    Vector3d la, lb;          // anchor from each centre of mass, body axes
    double stiffness = 0.0;   // angular drive (kN m / rad); <= 0: locked
    size_t source = 0;        // index in VesselPhysics::Joints()
    double force = 0.0, torque = 0.0;  // of the last step
};

struct StopRow {              // a wheel's travel limit or a contact against the static world; error < 0: still that far from it
    int body = -1;
    Vector3d u, point;
    double error = 0.0;
};

struct Row {
    int a = -1, b = -1;
    Vector3d l, ra, rb;       // linear direction (zero: angular row) and the two angular Jacobians
    double meff = 0.0, bias = 0.0, lambda = 0.0, lo = -1e300, impulseScale = 1.0, velScale = 1.0;
    bool keepBias = false;
    int joint = -1;
    bool angular = false, spring = false;
};

struct Solver {
    std::vector<Body> bodies;
    std::vector<Joint> joints;
    int positionIterations = 50, velocityIterations = 1, order = 0;

    static double Response(const std::vector<Body>& B, const Row& r) {
        double k = 0.0;
        if (r.a >= 0) k += B[r.a].im * Vector3d::Dot(r.l, r.l) + Vector3d::Dot(r.ra, B[r.a].ii * r.ra);
        if (r.b >= 0) k += B[r.b].im * Vector3d::Dot(r.l, r.l) + Vector3d::Dot(r.rb, B[r.b].ii * r.rb);
        return k;
    }

    void Step(double h, const std::vector<StopRow>& stops) {
        for (Body& b : bodies) {
            b.Prepare();
            b.v = b.v + b.force * (b.im * h);
            b.w = b.w + b.ii * b.moment * h;
        }
        std::vector<Row> stopRows, jointRows;
        for (const StopRow& s : stops) {
            Row r;
            r.a = s.body;
            r.l = s.u;
            r.ra = Vector3d::Cross(s.point - bodies[s.body].com, s.u);
            r.lo = 0.0;
            r.meff = 1.0 / Response(bodies, r);
            r.bias = s.error / h;
            r.keepBias = s.error < 0.0;  // a contact not yet closed keeps its allowance in the velocity iteration
            stopRows.push_back(r);
        }
        const Vector3d axes[3] = {Vector3d(1, 0, 0), Vector3d(0, 1, 0), Vector3d(0, 0, 1)};
        for (size_t j = 0; j < joints.size(); ++j) {
            const Joint& J = joints[j];
            const Body &A = bodies[J.a], &B = bodies[J.b];
            const Vector3d ra = A.q * J.la, rb = B.q * J.lb, err = (A.com + ra) - (B.com + rb);
            for (const Vector3d& x : axes) {
                Row r;
                r.a = J.a, r.b = J.b, r.l = x, r.joint = static_cast<int>(j);
                r.ra = Vector3d::Cross(ra, x), r.rb = Vector3d::Cross(rb, x);
                r.meff = 1.0 / Response(bodies, r);
                r.bias = -Vector3d::Dot(err, x) / h;
                r.keepBias = true;
                jointRows.push_back(r);
            }
            // relative rotation since the start, as a small-angle vector
            const QuaternionD d = (A.q * QuaternionD::Inverse(A.q0)) * QuaternionD::Inverse(B.q * QuaternionD::Inverse(B.q0));
            const double sg = d.w < 0.0 ? -2.0 : 2.0;
            const Vector3d ang(d.x * sg, d.y * sg, d.z * sg);
            for (const Vector3d& x : axes) {
                Row r;
                r.a = J.a, r.b = J.b, r.joint = static_cast<int>(j), r.angular = true;
                r.ra = x, r.rb = x;
                const double k = Response(bodies, r);
                r.keepBias = true;
                if (J.stiffness > 0.0) {  // implicit spring (PhysX eSPRING): x = 1 / (1 + h^2 k R)
                    const double a = h * h * J.stiffness, xx = 1.0 / (1.0 + a * k);
                    r.spring = true;
                    r.velScale = xx * a;
                    r.impulseScale = 1.0 - xx;
                    r.meff = xx;
                    r.bias = -h * J.stiffness * Vector3d::Dot(ang, x);
                } else {
                    r.meff = 1.0 / k;
                    r.bias = -Vector3d::Dot(ang, x) / h;
                }
                jointRows.push_back(r);
            }
        }
        std::vector<Row*> seq;
        if (order == 0) {
            for (Row& r : stopRows) seq.push_back(&r);
            for (Row& r : jointRows) seq.push_back(&r);
        } else {
            for (size_t j = joints.size(); j-- > 0;)
                for (size_t k = 0; k < 6; ++k) seq.push_back(&jointRows[6 * j + k]);
            for (Row& r : stopRows) seq.push_back(&r);
        }
        auto sweep = [&](bool conclude) {
            for (Row* p : seq) {
                Row& r = *p;
                double vn = 0.0;
                if (r.a >= 0) vn += Vector3d::Dot(r.l, bodies[r.a].v) + Vector3d::Dot(r.ra, bodies[r.a].w);
                if (r.b >= 0) vn -= Vector3d::Dot(r.l, bodies[r.b].v) + Vector3d::Dot(r.rb, bodies[r.b].w);
                const double bias = conclude && !r.keepBias ? 0.0 : r.bias;
                // PhysX solve1D: new = impulseMultiplier * applied + constant - velMultiplier * vn (a hard row: applied + (bias - vn) * meff)
                double nl = r.spring ? r.impulseScale * r.lambda + r.meff * bias - r.velScale * vn : r.lambda + (bias - vn) * r.meff;
                nl = std::max(nl, r.lo);
                const double d = nl - r.lambda;
                r.lambda = nl;
                if (r.a >= 0) bodies[r.a].v = bodies[r.a].v + r.l * (d * bodies[r.a].im), bodies[r.a].w = bodies[r.a].w + bodies[r.a].ii * r.ra * d;
                if (r.b >= 0) bodies[r.b].v = bodies[r.b].v - r.l * (d * bodies[r.b].im), bodies[r.b].w = bodies[r.b].w - bodies[r.b].ii * r.rb * d;
            }
        };
        for (int i = 0; i < positionIterations; ++i) sweep(false);
        for (Body& b : bodies) {
            b.com = b.com + b.v * h;
            const Vector3d dw = b.w * (0.5 * h);
            const QuaternionD dq = QuaternionD(dw.x, dw.y, dw.z, 0.0) * b.q;
            b.q = QuaternionD(b.q.x + dq.x, b.q.y + dq.y, b.q.z + dq.z, b.q.w + dq.w);
            const double n = std::sqrt(b.q.x * b.q.x + b.q.y * b.q.y + b.q.z * b.q.z + b.q.w * b.q.w);
            b.q = QuaternionD(b.q.x / n, b.q.y / n, b.q.z / n, b.q.w / n);
        }
        for (int i = 0; i < velocityIterations; ++i) sweep(true);
        for (size_t j = 0; j < joints.size(); ++j) {
            const Row* r = &jointRows[6 * j];
            joints[j].force = std::sqrt(r[0].lambda * r[0].lambda + r[1].lambda * r[1].lambda + r[2].lambda * r[2].lambda) / h;
            joints[j].torque = std::sqrt(r[3].lambda * r[3].lambda + r[4].lambda * r[4].lambda + r[5].lambda * r[5].lambda) / h;
        }
        stopForce = 0.0;
        for (const Row& r : stopRows) stopForce = std::max(stopForce, r.lambda / h);
    }
    double stopForce = 0.0;
};
}  // namespace wpfix18
