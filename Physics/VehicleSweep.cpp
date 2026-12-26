// SPDX-License-Identifier: Apache-2.0
#ifdef METRO_NATIVE_JOLT
// Jolt requires its main header first.
#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/CollisionDispatch.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#endif
#include "Physics/VehicleSweep.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace metro::physics {
namespace {
struct Axis {
    double x, y;
};
double project(Axis a, Axis b) { return a.x * b.x + a.y * b.y; }

bool validBox(const Footprint& b) {
    return std::isfinite(b.x) && std::isfinite(b.y) && std::isfinite(b.heading) &&
           std::isfinite(b.halfLength) && std::isfinite(b.halfWidth) && b.halfLength > 0 && b.halfWidth > 0;
}
double radiusAlong(const Footprint& b, Axis a, Axis forward, Axis right) {
    return std::abs(project(a, forward)) * b.halfLength + std::abs(project(a, right)) * b.halfWidth;
}
#ifdef METRO_NATIVE_JOLT
// This CLI/standalone core owns the native Jolt runtime. No registration is
// performed when building the dependency-free Unreal plugin.
struct SweepJoltRuntime {
    SweepJoltRuntime() {
        JPH::RegisterDefaultAllocator();
        JPH::Factory::sInstance = new JPH::Factory();
        JPH::RegisterTypes();
    }
    ~SweepJoltRuntime() {
        JPH::UnregisterTypes();
        delete JPH::Factory::sInstance;
        JPH::Factory::sInstance = nullptr;
    }
};
#endif
} // namespace

std::optional<double> sweepReference(const Footprint& mover, double dx, double dy, const Footprint& obstacle) {
    if (!validBox(mover) || !validBox(obstacle) || !std::isfinite(dx) || !std::isfinite(dy)) return {};
    const Axis f{std::cos(mover.heading), std::sin(mover.heading)}, r{-f.y, f.x};
    const Axis g{std::cos(obstacle.heading), std::sin(obstacle.heading)}, s{-g.y, g.x};
    const Axis relative{obstacle.x - mover.x, obstacle.y - mover.y}, travel{dx, dy};
    double enter = 0, exit = 1;
    // Continuous separating-axis test. The intersection of the four time
    // intervals is the contact interval, not merely an endpoint overlap.
    for (Axis axis : std::array<Axis, 4>{f, r, g, s}) {
        const double radius = radiusAlong(mover, axis, f, r) + radiusAlong(obstacle, axis, g, s);
        const double d = project(relative, axis), v = project(travel, axis);
        if (std::abs(v) < 1e-12) {
            if (std::abs(d) > radius) return {};
            continue;
        }
        const double t1 = (d - radius) / v, t2 = (d + radius) / v;
        enter = std::max(enter, std::min(t1, t2));
        exit = std::min(exit, std::max(t1, t2));
        if (enter > exit) return {};
    }
    return enter;
}

std::optional<double> sweepVehicle(const Footprint& mover, double dx, double dy, const Footprint& obstacle) {
#ifdef METRO_NATIVE_JOLT
    if (!validBox(mover) || !validBox(obstacle) || !std::isfinite(dx) || !std::isfinite(dy)) return {};
    if (dx == 0 && dy == 0) return sweepReference(mover, dx, dy, obstacle);
    // All current queries are 2D ground-plane contacts between upright boxes.
    // Keep initial-overlap semantics exact (a cast moving OUT of a box may be
    // rejected as backfacing by a physics engine).
    if (sweepReference(mover, 0, 0, obstacle)) return 0.0;
    static const SweepJoltRuntime runtime;
    (void)runtime;
    using namespace JPH;
    BoxShape moving(Vec3(float(mover.halfLength), 0.5f, float(mover.halfWidth)), 0.0f);
    BoxShape still(Vec3(float(obstacle.halfLength), 0.5f, float(obstacle.halfWidth)), 0.0f);
    moving.SetEmbedded();
    still.SetEmbedded();
    const auto rotation = [](double h) { return Quat::sRotation(Vec3::sAxisY(), float(-h)); };
    // Rebase to the moving box centre for float precision. World +y is Jolt +z.
    const Mat44 start = Mat44::sRotation(rotation(mover.heading));
    const Mat44 target = Mat44::sRotationTranslation(
        rotation(obstacle.heading), Vec3(float(obstacle.x - mover.x), 0, float(obstacle.y - mover.y)));
    const ShapeCast cast = ShapeCast::sFromWorldTransform(&moving, Vec3::sReplicate(1), start,
                                                          Vec3(float(dx), 0, float(dy)));
    ShapeCastSettings settings;
    settings.SetBackFaceMode(EBackFaceMode::CollideWithBackFaces);
    ClosestHitCollisionCollector<CastShapeCollector> hit;
    CollisionDispatch::sCastShapeVsShapeWorldSpace(cast, settings, &still, Vec3::sReplicate(1), ShapeFilter{}, target,
                                                   SubShapeIDCreator{}, SubShapeIDCreator{}, hit);
    if (!hit.HadHit()) return {};
    return std::clamp(double(hit.mHit.mFraction), 0.0, 1.0);
#else
    return sweepReference(mover, dx, dy, obstacle);
#endif
}

const char* vehicleSweepBackend() {
#ifdef METRO_NATIVE_JOLT
    return "jolt-native-5.3.0";
#else
    return "reference-swept-obb";
#endif
}
} // namespace metro::physics
