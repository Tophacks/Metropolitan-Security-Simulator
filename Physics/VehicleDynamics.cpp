// SPDX-License-Identifier: Apache-2.0
#include "Physics/VehicleDynamics.h"
#include "Physics/Angle.h"

#include <algorithm>
#include <array>
#include <cmath>

#ifdef METRO_NATIVE_JOLT
#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>
#endif

namespace metro::physics {

namespace {
constexpr double kPull = 9.81;
constexpr double kRestitution = 0.15; ///< bodywork crumples rather than bounces
constexpr double kScrape = 0.45;      ///< friction between two bodies
double inertia(const VehicleSpec& s) { return s.mass * (s.length * s.length + s.width * s.width) / 12; }
double approach(double v, double goal, double step) { return v < goal ? std::min(goal, v + step) : std::max(goal, v - step); }
} // namespace

double VehicleBody::forward() const {
    const Heading h = headingOf(heading);
    return vx * h.cos + vy * h.sin;
}
double VehicleBody::speed() const { return std::sqrt(vx * vx + vy * vy); }

double turningRadius(const VehicleSpec& s) { return std::sqrt(s.turn * s.turn + s.wheelbase * s.wheelbase / 4); }

double cornerSpeed(const VehicleSpec& s, double radius, double surface) {
    // Tall vehicles would lean over before their tyres slide.
    const double tip = kPull * s.width / 2 / s.centre;
    return std::min(s.top, std::sqrt(std::min(s.grip * surface, 0.8 * tip) * std::max(radius, turningRadius(s))));
}

double stoppingDistance(const VehicleSpec& s, double speed, double reaction, double surface) {
    return speed * reaction + speed * speed / (2 * s.emergency * surface);
}

void stepVehicle(const VehicleSpec& s, VehicleBody& b, const VehicleControls& c, double surface, double dt) {
    const auto [ch, sh] = headingOf(b.heading);
    double u = b.vx * ch + b.vy * sh, v = -b.vx * sh + b.vy * ch;
    b.steer = approach(b.steer, std::clamp(c.steer, -1.0, 1.0) / s.turn, 0.4 * dt);

    // Along the vehicle: engine power falls off toward top speed, brakes act against the motion, air and tyres resist.
    const double push = std::clamp(c.throttle, -0.4, 1.0) * s.drive * std::max(0.0, 1 - std::abs(u) / s.top);
    const double before = u;
    u += push * dt;
    const double drag = (std::clamp(c.brake, 0.0, 1.0) * s.emergency * surface + 0.12 + 0.0009 * u * u) * dt;
    u = approach(u, 0, drag);

    // Across: the tyres hold the vehicle on its arc as far as their grip goes; beyond that it slides.
    const double most = s.grip * surface * dt;
    const double turn = u * b.steer; // turn rate that the wheels ask for
    const double limit = std::abs(u) > 0.5 ? s.grip * surface / std::abs(u) : 10;
    const double wanted = std::clamp(turn, -limit, limit);
    const double spinGrip = s.grip * surface * s.mass * s.wheelbase / 2 / inertia(s); // greatest change of the turn rate
    const double spun = b.spin;
    b.spin = approach(b.spin, wanted, spinGrip * dt);
    const double slid = v;
    v = approach(v, 0, most);
    b.heading += (spun + b.spin) / 2 * dt;
    const auto [cn, sn] = headingOf(b.heading);
    b.vx = u * cn - v * sn;
    b.vy = u * sn + v * cn;
    b.x += b.vx * dt;
    b.y += b.vy * dt;

    // The body leans on its springs, out of the curve and forward under braking.
    const double w = 2 * 3.14159265358979 * s.spring;
    const double along = (u - before) / dt, across = u * b.spin + (v - slid) / dt;
    const auto lean = [&](double& angle, double& rate, double load, double arm) {
        const double rest = std::clamp(load * s.centre / (w * w * arm * arm), -0.14, 0.14);
        rate += (w * w * (rest - angle) - 0.7 * w * rate) * dt;
        angle += rate * dt;
    };
    lean(b.roll, b.rollRate, across, s.width / 2 + 0.3);
    lean(b.pitch, b.pitchRate, -along, s.wheelbase / 2);
}

Footprint footprintOf(const VehicleSpec& s, const VehicleBody& b) { return {b.x, b.y, b.heading, s.length / 2, s.width / 2}; }

int sideOf(const VehicleSpec& s, const VehicleBody& b, double x, double y) {
    const double dx = x - b.x, dy = y - b.y;
    const auto [c, n] = headingOf(b.heading);
    const double along = (dx * c + dy * n) / (s.length / 2), across = (dy * c - dx * n) / (s.width / 2);
    return std::abs(along) >= std::abs(across) ? (along > 0 ? 0 : 2) : (across > 0 ? 1 : 3);
}

Impact collideVehicles(const VehicleSpec& sa, VehicleBody& a, const VehicleSpec& sb, VehicleBody& b, bool fixedB) {
    struct Box {
        double cx, cy, ux, uy, l, w;
        double reach(double nx, double ny) const { return std::abs(ux * nx + uy * ny) * l + std::abs(-uy * nx + ux * ny) * w; }
    };
    const auto box = [](const VehicleSpec& s, const VehicleBody& v) {
        const Heading h = headingOf(v.heading);
        return Box{v.x, v.y, h.cos, h.sin, s.length / 2, s.width / 2};
    };
    const Box p = box(sa, a), q = box(sb, b);
    Impact k;
    const double dx = q.cx - p.cx, dy = q.cy - p.cy;
    double least = 1e18;
    for (const auto& axis : std::array<std::array<double, 2>, 4>{{{p.ux, p.uy}, {-p.uy, p.ux}, {q.ux, q.uy}, {-q.uy, q.ux}}}) {
        const double d = dx * axis[0] + dy * axis[1];
        const double depth = p.reach(axis[0], axis[1]) + q.reach(axis[0], axis[1]) - std::abs(d);
        if (depth <= 0) return k;
        if (depth < least) least = depth, k.nx = d < 0 ? -axis[0] : axis[0], k.ny = d < 0 ? -axis[1] : axis[1];
    }
    k.hit = true;
    k.depth = least;
    // The middle of all corners of one box that lie inside the other.
    double sx = 0, sy = 0;
    int n = 0;
    const auto corners = [&](const Box& of, const Box& in) {
        for (const double i : {-1.0, 1.0})
            for (const double j : {-1.0, 1.0}) {
                const double x = of.cx + i * of.l * of.ux - j * of.w * of.uy, y = of.cy + i * of.l * of.uy + j * of.w * of.ux;
                const double ex = x - in.cx, ey = y - in.cy;
                if (std::abs(ex * in.ux + ey * in.uy) <= in.l + 1e-9 && std::abs(-ex * in.uy + ey * in.ux) <= in.w + 1e-9)
                    sx += x, sy += y, ++n;
            }
    };
    corners(p, q);
    corners(q, p);
    k.x = n ? sx / n : (p.cx + q.cx) / 2;
    k.y = n ? sy / n : (p.cy + q.cy) / 2;

    const double ma = 1 / sa.mass, mb = fixedB ? 0 : 1 / sb.mass, ia = 1 / inertia(sa), ib = fixedB ? 0 : 1 / inertia(sb);
    const double share = ma / (ma + mb);
    a.x -= k.nx * least * share, a.y -= k.ny * least * share;
    b.x += k.nx * least * (1 - share), b.y += k.ny * least * (1 - share);

    const double ax = k.x - p.cx, ay = k.y - p.cy, bx = k.x - q.cx, by = k.y - q.cy;
    const double rx = (b.vx - b.spin * by) - (a.vx - a.spin * ay), ry = (b.vy + b.spin * bx) - (a.vy + a.spin * ax);
    const double approachSpeed = -(rx * k.nx + ry * k.ny);
    if (approachSpeed <= 0) return k; // already parting
    k.closing = approachSpeed;
    const auto resistance = [&](double x, double y) {
        const double ca = ax * y - ay * x, cb = bx * y - by * x;
        return ma + mb + ca * ca * ia + cb * cb * ib;
    };
    const double j = (1 + kRestitution) * approachSpeed / resistance(k.nx, k.ny);
    const double tx = -k.ny, ty = k.nx;
    const double t = std::clamp(-(rx * tx + ry * ty) / resistance(tx, ty), -kScrape * j, kScrape * j);
    const double ix = j * k.nx + t * tx, iy = j * k.ny + t * ty;
    a.vx -= ix * ma, a.vy -= iy * ma, a.spin -= (ax * iy - ay * ix) * ia;
    b.vx += ix * mb, b.vy += iy * mb, b.spin += (bx * iy - by * ix) * ib;
    const double size = std::sqrt(ix * ix + iy * iy);
    k.changeA = size * ma;
    k.changeB = size * mb;
    return k;
}

#ifdef METRO_NATIVE_JOLT
namespace {
class OneLayer final : public JPH::BroadPhaseLayerInterface {
  public:
    JPH::uint GetNumBroadPhaseLayers() const override { return 1; }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer) const override { return JPH::BroadPhaseLayer(0); }
};
class AllPairs final : public JPH::ObjectLayerPairFilter {
  public:
    bool ShouldCollide(JPH::ObjectLayer, JPH::ObjectLayer) const override { return true; }
};
class AllLayers final : public JPH::ObjectVsBroadPhaseLayerFilter {
  public:
    bool ShouldCollide(JPH::ObjectLayer, JPH::BroadPhaseLayer) const override { return true; }
};
} // namespace

void collideWithJolt(const VehicleSpec& sa, VehicleBody& a, const VehicleSpec& sb, VehicleBody& b) {
    using namespace JPH;
    static const bool ready = [] {
        RegisterDefaultAllocator();
        if (!Factory::sInstance) Factory::sInstance = new Factory();
        RegisterTypes();
        return true;
    }();
    (void)ready;
    TempAllocatorMalloc memory;
    JobSystemSingleThreaded jobs(cMaxPhysicsJobs);
    OneLayer layers;
    AllPairs pairs;
    AllLayers against;
    PhysicsSystem system;
    system.Init(4, 0, 4, 4, layers, against, pairs);
    system.SetGravity(Vec3::sZero());
    BodyInterface& bodies = system.GetBodyInterface();
    // World (x, y) is Jolt (x, z). Boxes are kept upright, as in the portable solver.
    const auto add = [&](const VehicleSpec& s, const VehicleBody& v) {
        BodyCreationSettings c(new BoxShape(Vec3(float(s.length / 2), 0.7f, float(s.width / 2)), 0.0f),
                               RVec3(float(v.x - a.x), 0, float(v.y - a.y)), Quat::sRotation(Vec3::sAxisY(), float(-v.heading)),
                               EMotionType::Dynamic, 0);
        c.mAllowedDOFs = EAllowedDOFs::TranslationX | EAllowedDOFs::TranslationZ | EAllowedDOFs::RotationY;
        c.mOverrideMassProperties = EOverrideMassProperties::MassAndInertiaProvided;
        c.mMassPropertiesOverride.mMass = float(s.mass);
        c.mMassPropertiesOverride.mInertia = Mat44::sScale(float(inertia(s)));
        c.mLinearDamping = c.mAngularDamping = 0;
        c.mRestitution = float(kRestitution);
        c.mFriction = float(kScrape);
        c.mLinearVelocity = Vec3(float(v.vx), 0, float(v.vy));
        c.mAngularVelocity = Vec3(0, float(-v.spin), 0);
        c.mMaxLinearVelocity = 200;
        return bodies.CreateAndAddBody(c, EActivation::Activate);
    };
    const double ox = a.x, oy = a.y;
    const BodyID one = add(sa, a), two = add(sb, b);
    system.Update(1.0f / 480, 1, &memory, &jobs);
    const auto read = [&](BodyID id, VehicleBody& v) {
        const RVec3 p = bodies.GetPosition(id);
        const Vec3 u = bodies.GetLinearVelocity(id);
        v.x = ox + double(p.GetX()), v.y = oy + double(p.GetZ());
        v.vx = double(u.GetX()), v.vy = double(u.GetZ());
        v.spin = -double(bodies.GetAngularVelocity(id).GetY());
    };
    read(one, a);
    read(two, b);
}
#endif

} // namespace metro::physics
