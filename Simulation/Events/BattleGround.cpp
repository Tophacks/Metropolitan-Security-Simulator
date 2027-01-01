// SPDX-License-Identifier: Apache-2.0
#include "Events/BattleGround.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace metro {

namespace {
constexpr double kDoorSight = 14, kOpening = 0.8, kBesideDoor = 1.7, kEnters = 1.3;

/// The room at a place in the plan, or -1 in a corridor.
int roomThere(const Interior& plan, int floor, double p, double q) {
    for (size_t i = 0; i < plan.rooms.size(); ++i)
        if (const Room& r = plan.rooms[i]; r.floor == floor && p >= r.p0 && p <= r.p1 && q >= r.q0 && q <= r.q1)
            return r.kind == RoomKind::Hall ? -1 : static_cast<int>(i);
    return -1;
}
bool withinPlan(const Interior& plan, double p, double q) {
    return p > 0.25 && q > 0.25 && p < plan.length - 0.25 && q < plan.depth - 0.25;
}
bool nearDoor(const Interior& plan, int room, double p, double q, double reach) {
    if (room < 0) return true;
    const Room& r = plan.rooms[static_cast<size_t>(room)];
    return std::hypot(p - r.doorP, q - r.doorQ) < reach;
}
/// Walls let nobody look through, doors do.
bool seesInside(const Interior& plan, int floor, double ap, double aq, double bp, double bq) {
    const double away = std::hypot(bp - ap, bq - aq);
    const int steps = 1 + static_cast<int>(away / 0.35);
    int room = roomThere(plan, floor, ap, aq);
    for (int i = 1; i <= steps; ++i) {
        const double u = static_cast<double>(i) / steps, p = lerp(ap, bp, u), q = lerp(aq, bq, u);
        const int next = roomThere(plan, floor, p, q);
        if (next == room) continue;
        if (!nearDoor(plan, room, p, q, kOpening) || !nearDoor(plan, next, p, q, kOpening)) return false;
        room = next;
    }
    return true;
}
double between(double ax, double ay, double bx, double by, double x, double y, double& along) {
    const double dx = bx - ax, dy = by - ay, l = std::max(1e-9, dx * dx + dy * dy);
    along = ((x - ax) * dx + (y - ay) * dy) / l;
    return std::hypot(ax + along * dx - x, ay + along * dy - y);
}
/// Whether the line from a to b passes over a vehicle.
bool overCar(const auto& k, double ax, double ay, double bx, double by) {
    const double pa = (ax - k.x) * k.c + (ay - k.y) * k.s, qa = (ay - k.y) * k.c - (ax - k.x) * k.s;
    const double pb = (bx - k.x) * k.c + (by - k.y) * k.s, qb = (by - k.y) * k.c - (bx - k.x) * k.s;
    double from = 0, to = 1;
    const auto cut = [&](double p, double q, double half) {
        const double d = q - p;
        if (std::abs(d) < 1e-9) return std::abs(p) < half;
        const double u = (-half - p) / d, v = (half - p) / d;
        from = std::max(from, std::min(u, v)), to = std::min(to, std::max(u, v));
        return from < to;
    };
    return cut(pa, pb, k.half) && cut(qa, qb, 0.95);
}
} // namespace

BattleGround::BattleGround(const Simulation& sim, double x, double y, double reach, const std::vector<Shelter>* more) : s_(sim) {
    sim.carsAround(x, y, reach, cars_);
    vehicles_ = cars_.size();
    if (more)
        for (const Shelter& k : *more) cars_.push_back({kNone, k.x, k.y, std::cos(k.h), std::sin(k.h), k.half});
}

bool BattleGround::sees(const combat::Spot& a, const combat::Spot& b) const {
    if (a.building != b.building) { // only through the main door
        const combat::Spot &in = a.building != kNone ? a : b, &out = a.building != kNone ? b : a;
        if (out.building != kNone || in.floor != 0) return false;
        const Interior& plan = s_.interior(in.building);
        double p, q, op, oq;
        plan.toPlan(in.x, in.y, p, q), plan.toPlan(out.x, out.y, op, oq);
        return oq < 0.3 && oq > -kDoorSight && q < 7 && std::abs(p - plan.entry) < 1.4 && std::abs(op - plan.entry) < 1 - oq;
    }
    if (a.building == kNone) return s_.inSight(a.x, a.y, b.x, b.y);
    if (a.floor != b.floor) return false;
    const Interior& plan = s_.interior(a.building);
    double p, q, op, oq;
    plan.toPlan(a.x, a.y, p, q), plan.toPlan(b.x, b.y, op, oq);
    return seesInside(plan, a.floor, p, q, op, oq);
}

bool BattleGround::free(const combat::Spot& at_) const {
    if (at_.building == kNone)
        return s_.outside(at_.x, at_.y) &&
               std::none_of(cars_.begin(), cars_.end(), [&](const auto& c) { return c.covers(at_.x, at_.y); });
    const Interior& plan = s_.interior(at_.building);
    double p, q;
    plan.toPlan(at_.x, at_.y, p, q);
    return withinPlan(plan, p, q);
}

double BattleGround::move(int64_t, combat::Spot& me, const combat::Spot& goal, double metres) {
    const auto walk = [&](double x, double y) {
        // Round what lies in the way, by the nearest corner of it. The city knows the vehicles itself.
        const double tx = x, ty = y;
        for (size_t i = vehicles_; i < cars_.size(); ++i) {
            const auto& k = cars_[i];
            if (std::hypot(k.x - me.x, k.y - me.y) > metres + k.half + 2 || !overCar(k, me.x, me.y, tx, ty)) continue;
            double least = 1e18;
            for (const double u : {-1.0, 1.0})
                for (const double v : {-1.0, 1.0}) {
                    const double p = u * (k.half + 0.5), q = v * 1.5, cx = k.x + p * k.c - q * k.s, cy = k.y + p * k.s + q * k.c;
                    const double here = std::hypot(cx - me.x, cy - me.y), all = here + std::hypot(tx - cx, ty - cy);
                    if (here > 0.4 && all < least && !overCar(k, me.x, me.y, cx, cy)) least = all, x = cx, y = cy;
                }
            break;
        }
        Place here{PlaceKind::Point, kNone, me.x, me.y, me.h}, to{PlaceKind::Point, kNone, x, y, 0};
        const double left = s_.walkTo(here, to, metres);
        me.x = here.x, me.y = here.y, me.h = here.heading;
        return x == tx && y == ty ? left : std::max(left, std::hypot(tx - me.x, ty - me.y));
    };
    if (me.building == kNone) {
        if (goal.building == kNone) return walk(goal.x, goal.y);
        const Place door = s_.doorstep(goal.building);
        const double left = std::hypot(door.x - me.x, door.y - me.y) < kEnters ? 0 : walk(door.x, door.y);
        if (left < kEnters) { // in
            const Interior& plan = s_.interior(goal.building);
            plan.toWorld(plan.entry, 0.7, me.x, me.y);
            me.building = goal.building, me.floor = 0, me.h = std::atan2(plan.qy, plan.qx);
        }
        return left + 8;
    }
    const Interior& plan = s_.interior(me.building);
    const auto stride = [&](double x, double y) {
        Place here{PlaceKind::Point, kNone, me.x, me.y, me.h};
        const double left = s_.strideInside(me.building, me.floor, here, x, y, metres);
        me.x = here.x, me.y = here.y, me.h = here.heading;
        return left;
    };
    const int floor = goal.building == me.building ? goal.floor : 0;
    if (floor != me.floor) { // up or down, one floor at a time
        for (const int k : plan.ofKind[idx(RoomKind::Stairs)]) {
            const Room& r = plan.rooms[static_cast<size_t>(k)];
            if (r.floor != me.floor) continue;
            double x, y;
            plan.toWorld((r.p0 + r.p1) / 2, (r.q0 + r.q1) / 2, x, y);
            const double left = stride(x, y);
            if (left < 0.5) me.floor += floor > me.floor ? 1 : -1;
            return left + 9 * std::abs(floor - me.floor);
        }
        return 0; // no stairs
    }
    if (goal.building == me.building) return stride(goal.x, goal.y);
    double x, y;
    plan.toWorld(plan.entry, 0.5, x, y);
    const double left = stride(x, y);
    if (left < 0.6) {
        const Place door = s_.doorstep(me.building);
        me.x = door.x, me.y = door.y, me.h = door.heading, me.building = kNone, me.floor = 0;
    }
    return left + 8;
}

double BattleGround::shelter(const combat::Spot& me, const combat::Spot& from) const {
    if (me.building != from.building) return sees(me, from) ? 0.3 : 0.95;
    if (me.building == kNone) {
        if (!s_.inSight(me.x, me.y, from.x, from.y)) return 0.95;
        double best = 0;
        for (const auto& c : cars_)
            if (std::hypot(c.x - me.x, c.y - me.y) < c.half + 1.4 && overCar(c, me.x, me.y, from.x, from.y)) best = 0.75;
        if (best > 0) return best;
        const double way = std::atan2(from.y - me.y, from.x - me.x); // at a corner: a step aside they would be hidden
        for (const double side : {-1.57, 1.57})
            if (const double x = me.x + 1.3 * std::cos(way + side), y = me.y + 1.3 * std::sin(way + side);
                !s_.inSight(x, y, from.x, from.y))
                return 0.6;
        return 0;
    }
    if (me.floor != from.floor) return 0.95;
    const Interior& plan = s_.interior(me.building);
    double p, q, fp, fq;
    plan.toPlan(me.x, me.y, p, q), plan.toPlan(from.x, from.y, fp, fq);
    if (!seesInside(plan, me.floor, p, q, fp, fq)) return 0.95;
    const int mine = roomThere(plan, me.floor, p, q), theirs = roomThere(plan, me.floor, fp, fq);
    if (mine != theirs &&
        ((mine >= 0 && nearDoor(plan, mine, p, q, kBesideDoor)) || (theirs >= 0 && nearDoor(plan, theirs, p, q, kBesideDoor))))
        return 0.6;
    if (mine >= 0)
        for (const Seat& k : plan.rooms[static_cast<size_t>(mine)].spots) {
            if (!*k.item || k.iw * k.id < 0.25) continue;
            double along;
            const double off = between(p, q, fp, fq, k.ip, k.iq, along);
            if (along > 0 && along < 1 && off < 0.6 && std::hypot(k.ip - p, k.iq - q) < 1.8) return 0.55;
        }
    return 0;
}

void BattleGround::shelters(const combat::Spot& me, const combat::Spot& threat, double reach,
                            std::vector<combat::Spot>& out) const {
    const auto offer = [&](double x, double y) {
        combat::Spot p = me;
        p.x = x, p.y = y;
        if (std::hypot(x - me.x, y - me.y) < reach && free(p) && shelter(p, threat) > 0.35) out.push_back(p);
    };
    if (me.building == kNone) {
        for (const auto& c : cars_) {
            if (std::hypot(c.x - me.x, c.y - me.y) > reach + c.half) continue;
            for (const double u : {-0.8, 0.0, 0.8})
                for (const double v : {-1.55, 1.55}) offer(c.x + u * c.half * c.c - v * c.s, c.y + u * c.half * c.s + v * c.c);
            for (const double u : {-1.0, 1.0}) offer(c.x + u * (c.half + 0.6) * c.c, c.y + u * (c.half + 0.6) * c.s);
        }
        std::set<Id> near;
        s_.ways().around(me.x, me.y, reach, near);
        for (const Id b : near)
            for (int k = 0; k < 4; ++k)
                if (nav::Spot p; s_.ways().corner(4 * int64_t{b} + k, p)) offer(p.x, p.y);
    } else {
        const Interior& plan = s_.interior(me.building);
        double p, q, x, y, tp, tq;
        plan.toPlan(me.x, me.y, p, q), plan.toPlan(threat.x, threat.y, tp, tq);
        for (const Room& r : plan.rooms) {
            if (r.floor != me.floor || r.kind == RoomKind::Hall) continue;
            const double in = r.doorQ > (r.q0 + r.q1) / 2 ? -1 : 1; // from the door into the room
            if (std::hypot(r.doorP - p, r.doorQ - q) < reach)
                for (const double side : {-1.0, 1.0})
                    for (const double deep : {0.55, -0.6}) {
                        plan.toWorld(r.doorP + side, r.doorQ + deep * in, x, y);
                        offer(x, y);
                    }
            for (const Seat& k : r.spots) {
                if (!*k.item || k.iw * k.id < 0.25 || std::hypot(k.ip - p, k.iq - q) > reach) continue;
                const double way = std::atan2(k.iq - tq, k.ip - tp), off = 0.5 * std::max(k.iw, k.id) + 0.45;
                const double gp = k.ip + off * std::cos(way), gq = k.iq + off * std::sin(way);
                if (gp < r.p0 + 0.2 || gp > r.p1 - 0.2 || gq < r.q0 + 0.2 || gq > r.q1 - 0.2) continue;
                plan.toWorld(gp, gq, x, y);
                offer(x, y);
            }
        }
    }
    std::sort(out.begin(), out.end(), [&](const combat::Spot& a, const combat::Spot& b) {
        const double p = std::hypot(a.x - me.x, a.y - me.y), q = std::hypot(b.x - me.x, b.y - me.y);
        return p != q ? p < q : a.x < b.x;
    });
}

} // namespace metro
