// SPDX-License-Identifier: Apache-2.0
// Network routing and movement. Every traveller moves edge by edge, so a closure is met when the traveller reaches it.
#include "Institutions/Fleet.h"
#include "World/Simulation.h"
#include "World/Street.h"
#include "Transportation/LaneMotion.h"

#include <algorithm>
#include <cmath>
#include <queue>

namespace metro {

namespace {
constexpr double kWalkSpeed = 1.4;
constexpr double kQueuePatience = 90;  ///< seconds in a queue before a driver looks for another street
constexpr SimTime kDetour = 2 * kHour; ///< regional detour when no route exists inside the modelled network
} // namespace

double Simulation::edgeSeconds(const Edge& e) const {
    // Volume-delay curve in the form used by the US Bureau of Public Roads: 1 + 0.15 (v/c)^4.
    const double ratio = std::min(e.load / (e.capacity * (1 - e.blocked)), 3.0);
    const double square = ratio * ratio;
    double t = e.length / e.speed * (1 + 0.15 * square * square);
    if (e.condition < 0.5) t *= 1.35;
    if (w.weather == Weather::Storm || w.weather == Weather::Snow) t *= 1.25;
    return t;
}

std::vector<Id> Simulation::findPath(Id from, Id to, bool water, bool emergency, bool landDriver, bool through) const {
    std::vector<Id> path;
    if (from == to || from == kNone || to == kNone) return path;
    if (stamp_.size() != w.nodes.size()) {
        stamp_.assign(w.nodes.size(), 0);
        cost_.assign(w.nodes.size(), 0);
        prevEdge_.assign(w.nodes.size(), kNone);
        ahead_.assign(w.nodes.size(), 0);
        round_ = 0;
    }
    ++round_;
    const Node goal = at(w.nodes, to);
    // Admissible heuristic: no edge is faster than 27.8 m/s, and emergency vehicles at most halve the time.
    const double perMetre = (emergency ? 0.5 : 1.0) / 27.8;
    const auto estimate = [&](Id n) { // once per junction and search
        const double dx = at(w.nodes, n).x - goal.x, dy = at(w.nodes, n).y - goal.y;
        return at(ahead_, n) = std::sqrt(dx * dx + dy * dy) * perMetre;
    };

    using Entry = std::pair<double, Id>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
    at(stamp_, from) = round_;
    at(cost_, from) = 0;
    at(prevEdge_, from) = kNone;
    open.push({estimate(from), from});
    while (!open.empty()) {
        const auto [f, n] = open.top();
        open.pop();
        if (n == to) break;
        const double base = at(cost_, n);
        if (f > base + at(ahead_, n) + 1e-9) continue; // superseded entry
        for (Id id : at(w.nodes, n).edges) {
            const Edge& e = at(w.edges, id);
            if ((e.closures > 0 && !through) || (e.kind == RoadKind::Water) != water) continue;
            if (landDriver && e.from != n && e.oneWay()) continue;
            const Id next = e.from == n ? e.to : e.from;
            const double c = base + (emergency ? e.length / e.speed * 0.55 : edgeSeconds(e)) +
                             (landDriver && !water ? obstructionDelay(id, n) : 0);
            const bool known = at(stamp_, next) == round_;
            if (known && c >= at(cost_, next)) continue;
            at(stamp_, next) = round_;
            at(cost_, next) = c;
            at(prevEdge_, next) = id;
            open.push({c + (known ? at(ahead_, next) : estimate(next)), next});
        }
    }
    if (at(stamp_, to) != round_) return path;
    for (Id n = to; n != from;) {
        const Id id = at(prevEdge_, n);
        path.push_back(id);
        const Edge& e = at(w.edges, id);
        n = e.from == n ? e.to : e.from;
    }
    std::reverse(path.begin(), path.end());
    return path;
}

double Simulation::pathSeconds(const std::vector<Id>& path, bool emergency) const {
    double t = 0;
    for (Id id : path) t += emergency ? at(w.edges, id).length / at(w.edges, id).speed * 0.55 : edgeSeconds(at(w.edges, id));
    return t;
}

void Simulation::closeEdge(Id edge) { ++at(w.edges, edge).closures; }
void Simulation::openEdge(Id edge) {
    Edge& e = at(w.edges, edge);
    if (e.closures > 0) --e.closures;
}

// --- Trips ------------------------------------------------------------------------------------------------------------------

Simulation::Access Simulation::accessOf(const Place& p) const {
    Access a;
    if (p.kind == PlaceKind::Space) {
        const Space& s = at(parking_->spaces, p.id);
        a.edge = s.edge;
        a.along = s.along;
        a.side = s.side;
        a.out[0] = {s.x, s.y, s.z};
        for (int k = 0; k < s.ways; ++k) a.out[a.count++] = s.way[k];
        return a;
    }
    double heading;
    placePosition(p, a.out[0].x, a.out[0].y, heading, &a.out[0].z);
    if (p.kind == PlaceKind::Vehicle) return a;
    double nearest = 1e18;
    const auto project = [&](Id id) {
        const Edge& e = at(w.edges, id);
        if (!e.points.empty()) {
            const RoadFoot f = roadFoot(w, e, a.out[0].x, a.out[0].y);
            if (f.away < nearest - 1e-6) nearest = f.away, a.edge = id, a.along = f.along;
            return;
        }
        const Node &m = at(w.nodes, e.from), &n = at(w.nodes, e.to);
        const double ux = (n.x - m.x) / e.length, uy = (n.y - m.y) / e.length;
        const double t = std::clamp((a.out[0].x - m.x) * ux + (a.out[0].y - m.y) * uy, 0.0, e.length);
        const double away = std::hypot(m.x + ux * t - a.out[0].x, m.y + uy * t - a.out[0].y);
        if (away < nearest - 1e-6) nearest = away, a.edge = id, a.along = t;
    };
    if (p.kind == PlaceKind::Building) {
        if (const Id e = streetInFront(at(w.buildings, p.id)); e != kNone) project(e);
    } else if (p.kind == PlaceKind::Point) {
        for (Id e : at(w.nodes, p.id).edges) project(e);
    }
    return a;
}

namespace {
constexpr double kCorner = 9; ///< a lane ends this far before the middle of a junction
struct Lane {
    double x, y, ux, uy, length, off;
    const Edge* course = nullptr; ///< of an imported map; `off` is then the distance beyond the kerb, or 0 for the driving lane
    int side = 0;                 ///< travel runs from Edge::from (0) or toward it (1)
    Point2 at(double t) const {
        if (!course) return {x + ux * t - uy * off, y + uy * t + ux * off};
        const double along = side ? length - t : t, right = roadColumn(*course, along, off > 0, side) + off;
        const RoadSpot s = roadSpot(*course, along, side ? -right : right);
        return {s.x, s.y, s.z};
    }
    double heading(double t) const { return roadSpot(*course, side ? length - t : t, 0).heading + (side ? 3.14159265358979 : 0); }
    double cut() const { return course ? 0 : std::min(kCorner, length * 0.3); } // a course ends where its junction begins
    /// From `t0` to `t1`, through every bend between.
    void trace(double t0, double t1, const auto& add) const {
        add(at(t0));
        if (course) {
            const auto& p = course->points;
            for (size_t i = 0; i < p.size(); ++i) {
                const double t = side ? length - p[p.size() - 1 - i].s : p[i].s;
                if (t > t0 + 0.05 && t < t1 - 0.05) add(at(t));
            }
        }
        add(at(t1));
    }
    Point2 start() const { return at(cut()); }
    Point2 end() const { return at(length - cut()); }
};
} // namespace

/// The lane or pavement on the right-hand side of `edge` for somebody who leaves node `from`.
static Lane laneOf(const World& w, Id edge, Id from, const Mover& m) {
    const Edge& e = at(w.edges, edge);
    const Node &a = at(w.nodes, from), &b = at(w.nodes, e.from == from ? e.to : e.from);
    const bool foot = m.mode == TravelMode::Walk;
    if (!e.points.empty()) return {0, 0, 0, 0, e.length, foot ? 0.5 + 0.35 * (m.owner % 5) : 0, &e, e.from == from ? 0 : 1};
    return {a.x,
            a.y,
            (b.x - a.x) / e.length,
            (b.y - a.y) / e.length,
            e.length,
            foot ? roadWidth(e.kind) / 2 + 1.5 + 0.45 * (m.owner % 5) : laneOffset(e.kind)};
}

/// The line that the present stage of a trip follows.
Simulation::Track Simulation::trackOf(const Mover& m) const {
    Track t;
    t.p.reserve(12);
    const auto add = [&](Point2 p) { t.p.push_back(p); };
    const auto other = [&](Id edge, Id node) {
        return at(w.edges, edge).from == node ? at(w.edges, edge).to : at(w.edges, edge).from;
    };
    const bool wheels = m.mode == TravelMode::Drive;
    /// Joins the traffic a little ahead of a kerbside space, and leaves it a little before one.
    const auto merge = [&](const Access& a, double sign) { return a.side != 0 && wheels ? 6.0 * sign : 0.0; };
    const auto mouth = [&](const Access& a, Id leaving, const Lane& l, double shift) {
        const double along = at(w.edges, a.edge).from == leaving ? a.along : l.length - a.along;
        return std::clamp(along + shift, 0.0, l.length);
    };
    /// The curve through a junction of an imported map, between two lanes that end at its edge.
    const auto corner = [&](const Lane& in, const Lane& out) {
        if (!in.course || !out.course) return;
        const Point2 p = in.end(), q = out.start();
        const double h = in.heading(in.length), k = out.heading(0), d = std::hypot(q.x - p.x, q.y - p.y) * 0.4;
        if (d < 1) return;
        const double ax = p.x + std::cos(h) * d, ay = p.y + std::sin(h) * d, bx = q.x - std::cos(k) * d,
                     by = q.y - std::sin(k) * d;
        for (int i = 1; i < 6; ++i) {
            const double f = i / 6.0, g = 1 - f;
            add({g * g * g * p.x + 3 * g * g * f * ax + 3 * g * f * f * bx + f * f * f * q.x,
                 g * g * g * p.y + 3 * g * g * f * ay + 3 * g * f * f * by + f * f * f * q.y, lerp(p.z, q.z, f)});
        }
    };
    if (m.stage == Stage::Direct) {
        const Access a = accessOf(m.from), b = accessOf(m.to);
        for (int k = 0; k < (m.step < 0 ? 1 : a.count); ++k) add(a.out[k]);
        if (m.step >= 0) { // along the street that both face
            const Id leaving = b.along >= a.along ? at(w.edges, a.edge).from : at(w.edges, a.edge).to;
            const Lane l = laneOf(w, a.edge, leaving, m);
            l.trace(mouth(a, leaving, l, merge(a, 1)), mouth(b, leaving, l, merge(b, -1)), add);
            for (int k = b.count; k-- > 1;) add(b.out[k]);
        }
        add(b.out[0]);
        return t;
    }
    /// Where the previous stretch ended: the end of the last edge travelled, or of the way out of the place where it all began.
    const auto last = [&](Id node, int step, const Lane* next) {
        Id e = kNone;
        if (step > 0) {
            e = at(m.path, step - 1);
        } else {
            const Access a = accessOf(m.from);
            if (a.edge == kNone) return add(a.out[0]);
            e = a.edge;
        }
        const Lane l = laneOf(w, e, other(e, node), m);
        add(l.end());
        if (next) corner(l, *next);
    };
    if (m.stage == Stage::Depart) {
        const Access a = accessOf(m.from);
        for (int k = 0; k < a.count; ++k) add(a.out[k]);
        if (a.edge != kNone) {
            const Id leaving = other(a.edge, m.node);
            const Lane l = laneOf(w, a.edge, leaving, m);
            const double from = mouth(a, leaving, l, merge(a, 1));
            if (l.course)
                l.trace(from, l.length, add);
            else
                add(l.at(from)), add(l.end());
        }
    } else if (m.stage == Stage::Arrive) {
        const Access b = accessOf(m.to);
        if (b.edge != kNone) {
            const Lane l = laneOf(w, b.edge, m.node, m);
            last(m.node, sizeOf(m.path), &l);
            const double to = mouth(b, m.node, l, merge(b, -1));
            if (l.course)
                l.trace(0, to, add);
            else
                add(l.start()), add(l.at(to));
        } else {
            last(m.node, sizeOf(m.path), nullptr);
        }
        for (int k = b.count; k-- > 0;) add(b.out[k]);
    } else if (m.step < sizeOf(m.path)) {
        const Lane l = laneOf(w, at(m.path, m.step), m.node, m);
        last(m.node, m.step, &l);
        l.trace(l.cut(), l.length - l.cut(), add);
    } else {
        add({at(w.nodes, m.node).x, at(w.nodes, m.node).y, at(w.nodes, m.node).z});
    }
    return t;
}

double Simulation::Track::length() const {
    double d = 0;
    for (size_t k = 1; k < p.size(); ++k) d += trackSegmentLength(p[k].x - p[k - 1].x, p[k].y - p[k - 1].y);
    return d;
}

/// Begins a trip between two places. With a `vehicle` that vehicle makes the trip; otherwise the person walks or takes a bus.
Id Simulation::startMover(MoverKind kind, Id owner, const Place& from, const Place& to, TravelMode mode, double speedFactor,
                          bool emergency, SimTime delay, Id vehicle) {
    Id id;
    if (w.freeMovers.empty()) {
        id = sizeOf(w.movers);
        w.movers.emplace_back();
    } else {
        id = w.freeMovers.back();
        w.freeMovers.pop_back();
    }
    const int generation = at(w.movers, id).generation;
    Mover& m = at(w.movers, id);
    m = Mover{};
    m.generation = generation;
    m.kind = kind;
    m.owner = owner;
    m.active = true;
    m.mode = mode;
    m.speedFactor = speedFactor;
    m.from = from;
    m.to = to;
    m.vehicle = vehicle;
    m.distancePrepaid = false;
    // The departing car no longer obstructs its own proposed route.
    if (vehicle != kNone && at(w.vehicles, vehicle).place.kind == PlaceKind::Point) removeStanding(at(w.vehicles, vehicle));

    const Access a = accessOf(from), b = accessOf(to);
    const bool wheels = mode == TravelMode::Drive;
    const auto end = [&](const Access& x, const Place& p, const Point2& toward, bool leaving) {
        if (x.edge == kNone) return nodeOf(p);
        const Edge& e = at(w.edges, x.edge);
        if (wheels && e.oneWay()) return leaving ? e.to : e.from;
        if (wheels && x.side != 0) return (x.side > 0) == leaving ? e.to : e.from;
        const Node &f = at(w.nodes, e.from), &t = at(w.nodes, e.to);
        const double u = std::abs(f.x - toward.x) + std::abs(f.y - toward.y) + (leaving ? x.along : 0);
        const double v = std::abs(t.x - toward.x) + std::abs(t.y - toward.y) + (leaving ? e.length - x.along : 0);
        return u <= v ? e.from : e.to;
    };
    m.node = end(a, from, b.out[0], true);
    m.target = end(b, to, a.out[0], false);
    const auto plot = [&](const Place& p) {
        return p.kind == PlaceKind::Building ? p.id : p.kind == PlaceKind::Space ? at(parking_->spaces, p.id).building : kNone;
    };
    const bool samePlot = !wheels && plot(from) != kNone && plot(from) == plot(to);
    const bool against = wheels && a.edge != kNone && at(w.edges, a.edge).oneWay() && b.along < a.along; // round the block
    if (samePlot || (a.edge != kNone && a.edge == b.edge && !against)) {
        m.stage = Stage::Direct;
        if (samePlot) m.step = -1; // straight across the plot
        if (vehicle != kNone && to.kind == PlaceKind::Space) at(taken_, to.id) = vehicle;
    } else {
        std::vector<Id> path =
            findPath(m.node, m.target, vehicle != kNone && isVessel(at(w.vehicles, vehicle).kind), emergency, wheels);
        at(w.movers, id).path = std::move(path);
        m.stage = Stage::Depart;
        if (!m.path.empty()) carry(m, m.path[0]);
    }
    if (vehicle != kNone) {
        Vehicle& v = at(w.vehicles, vehicle);
        v.mover = id;
        ++v.trips;
    }
    m.priority = kind == MoverKind::Unit && speedFactor > 1 && wheels && !isVessel(at(w.vehicles, vehicle).kind);
    m.entered = w.now + delay;
    planStroll(m);
    schedule(m.leaves, EventType::MoverStep, id, m.generation);
    return id;
}

/// Moves the traffic load of a driver to another edge, or to none.
void Simulation::carry(Mover& m, Id edge) {
    if (m.mode != TravelMode::Drive || m.on == edge) return;
    if (m.on != kNone) at(w.edges, m.on).load = std::max(0.0, at(w.edges, m.on).load - 1);
    m.on = edge;
    if (edge != kNone) at(w.edges, edge).load += 1;
}

/// Enters the next edge of the path, or finds a way around if it is closed.
void Simulation::proceed(Id mover) {
    Mover& m = at(w.movers, mover);
    m.stage = Stage::Network;
    m.trafficDelay = 0;
    m.obstructionDelay = 0;
    m.trafficMotion.clear();
    const bool emergency = m.kind == MoverKind::Unit && m.speedFactor > 1;
    // Where every way is closed, crews are let through the barrier.
    const bool passes = w.society.enabled && m.kind == MoverKind::Unit && m.mode == TravelMode::Drive && m.vehicle != kNone &&
                        !isVessel(at(w.vehicles, m.vehicle).kind);
    if (m.path.empty() && passes) m.path = findPath(m.node, m.target, false, emergency, true, true);
    if (!m.path.empty() && at(w.edges, at(m.path, m.step)).closures > 0) {
        std::vector<Id> path = findPath(m.node, m.target, at(w.edges, at(m.path, m.step)).kind == RoadKind::Water, emergency,
                                        m.mode == TravelMode::Drive);
        if (path.empty() && passes) path = findPath(m.node, m.target, false, emergency, true, true);
        if (path.empty())
            m.path.clear(), m.step = 0;
        else
            m.path.resize(static_cast<size_t>(m.step)), m.path.insert(m.path.end(), path.begin(), path.end());
        ++w.reroutes;
    }
    if (!m.path.empty() && m.mode == TravelMode::Drive && stationaryObstructions(at(m.path, m.step), m.node) > 0) {
        const auto path = findPath(m.node, m.target, false, emergency, true);
        // Only replace if the route actually differs. If the best route still
        // uses this stretch, its admission takes the obstruction delay.
        if (!path.empty() && !std::equal(path.begin(), path.end(), m.path.begin() + m.step, m.path.end())) {
            m.path.resize(static_cast<size_t>(m.step));
            m.path.insert(m.path.end(), path.begin(), path.end());
            ++w.reroutes;
        }
    }
    // A driver who sees that a queue will not clear for some signals takes another street, if that is quicker.
    if (!m.path.empty() && m.mode == TravelMode::Drive && !emergency) {
        const Id edge = at(m.path, m.step);
        Edge& e = at(w.edges, edge);
        const SimTime queue = e.trafficNext[e.from == m.node ? 0 : 1] - w.now;
        const double usual = edgeSeconds(e);
        if (e.kind != RoadKind::Water && static_cast<double>(queue) > usual + kQueuePatience) {
            const std::vector<Id> rest(m.path.begin() + m.step, m.path.end());
            ++e.closures;
            const auto path = findPath(m.node, m.target, false, false, true);
            --e.closures;
            const double waiting = static_cast<double>(queue) - usual;
            if (!path.empty() && pathSeconds(path, false) + 15 < pathSeconds(rest, false) + waiting) {
                m.path.resize(static_cast<size_t>(m.step));
                m.path.insert(m.path.end(), path.begin(), path.end());
                ++w.reroutes;
                ++w.emergency.stats.queueReroutes;
            }
        }
    }
    if (m.path.empty()) { // cut off: a detour outside the modelled network
        ++w.strandedTrips;
        carry(m, kNone);
        m.entered = w.now;
        m.leaves = w.now + (emergency ? kDetour / 4 : kDetour);
        schedule(m.leaves, EventType::MoverStep, mover, m.generation);
        return;
    }
    enterEdge(mover);
}

void Simulation::enterEdge(Id mover) {
    Mover& m = at(w.movers, mover);
    Edge& e = at(w.edges, at(m.path, m.step));
    double seconds;
    if (m.mode == TravelMode::Walk)
        seconds = e.length / kWalkSpeed;
    else
        seconds = (m.kind == MoverKind::Unit && m.speedFactor > 1 ? e.length / e.speed : edgeSeconds(e)) / m.speedFactor;
    if (!e.points.empty()) seconds *= std::max(1.0, trackOf(m).length() / e.length); // the junction before it takes time as well
    carry(m, at(m.path, m.step));
    if (m.mode == TravelMode::Drive) e.dayVolume += 1;
    m.entered = w.now;
    if (m.mode == TravelMode::Drive && e.kind != RoadKind::Water) {
        const double metres = e.length;
        driveEdge(mover, seconds);
        return mayBreakDown(mover, metres);
    }
    if (m.mode == TravelMode::Walk) roundScene(m, at(m.path, m.step));
    m.leaves = w.now + std::max<SimTime>(1, static_cast<SimTime>(seconds + 0.5));
    if (m.mode == TravelMode::Walk && w.now + kDay > m.leaves) {
        const Id far = e.from == m.node ? e.to : e.from;
        if (!signalised(w, far)) w.emergency.crossings.push_back({far, m.leaves});
    }
    schedule(m.leaves, EventType::MoverStep, mover, m.generation);
}

/// The last stretch, from the junction to the destination.
void Simulation::approach(Id mover) {
    Mover& m = at(w.movers, mover);
    m.stage = Stage::Arrive;
    m.trafficDelay = 0;
    m.obstructionDelay = 0;
    m.trafficMotion.clear();
    m.swerves.clear();
    if (m.vehicle != kNone) {
        const Vehicle& v = at(w.vehicles, m.vehicle);
        if (m.to.kind == PlaceKind::Space && at(taken_, m.to.id) != kNone) { // somebody was quicker
            ++w.spacesTaken;
            const Id building = at(parking_->spaces, m.to.id).building;
            const Id other =
                m.kind == MoverKind::Unit ? kNone : findSpace(v, building, m.node, worksAt(m.kind, m.owner, building));
            m.to = other == kNone ? kerbAt(m.node, kNone, vehicleLength(v.kind)) : Place{PlaceKind::Space, other};
            if (other == kNone) {
                ++w.unparked;
            } else {
                const Space& s = at(parking_->spaces, other);
                const Edge& e = at(w.edges, s.edge);
                const Id target = e.oneWay() || s.side > 0 ? e.from : s.side < 0 ? e.to : s.node;
                if (target != m.node) {
                    const std::vector<Id> path = findPath(m.node, target, false, false, m.mode == TravelMode::Drive);
                    if (!path.empty()) {
                        m.target = target;
                        m.path.insert(m.path.end(), path.begin(), path.end());
                        m.step = sizeOf(m.path) - sizeOf(path);
                        return proceed(mover);
                    }
                }
            }
        } else if (m.to.kind == PlaceKind::Node) {
            m.to = kerbAt(m.node, m.path.empty() ? kNone : m.path.back(), vehicleLength(v.kind));
        }
        if (m.to.kind == PlaceKind::Space) at(taken_, m.to.id) = m.vehicle;
    }
    m.step = std::max(0, sizeOf(m.path) - 1); // still counted on the last edge
    m.entered = w.now;
    planStroll(m);
    schedule(m.leaves, EventType::MoverStep, mover, m.generation);
}

void Simulation::moverStep(Id mover, int generation) {
    Mover& m = at(w.movers, mover);
    if (!m.active || m.generation != generation) return;
    // Terminal stretches are recorded by stopMover, so no stage is counted twice.
    if (m.stage == Stage::Direct || m.stage == Stage::Arrive) return moverArrived(mover);
    recordTravel(m);
    if (m.stage == Stage::Depart) {
        if (m.vehicle != kNone && m.from.kind == PlaceKind::Space && at(taken_, m.from.id) == m.vehicle)
            at(taken_, m.from.id) = kNone;
        if (m.node == m.target) return approach(mover);
        return proceed(mover);
    }
    if (m.path.empty()) { // end of a detour
        m.node = m.target;
        m.from = {PlaceKind::Node, m.target};
        return approach(mover);
    }
    const Edge& e = at(w.edges, at(m.path, m.step));
    m.node = e.from == m.node ? e.to : e.from;
    ++m.step;
    if (m.node == m.target) return approach(mover);
    proceed(mover);
}

void Simulation::stopMover(Id mover) {
    if (mover == kNone) return;
    Mover& m = at(w.movers, mover);
    if (!m.active) return;
    recordTravel(m);
    // An early cancellation can remove the last admission while older cars remain.
    // Repair that lane's tail only on cancellation, rather than scanning on each entry.
    if (m.stage == Stage::Network && m.mode == TravelMode::Drive && m.on != kNone && m.leaves > w.now) {
        Edge& e = at(w.edges, m.on);
        Id& tail = e.trafficTail[e.from == m.node ? 0 : 1];
        if (tail == mover) {
            tail = kNone;
            for (Id id = 0; id < sizeOf(w.movers); ++id) {
                const auto& other = at(w.movers, id);
                if (id == mover || !other.active || other.stage != Stage::Network || other.mode != TravelMode::Drive ||
                    other.node != m.node || other.on != m.on || other.step >= sizeOf(other.path) ||
                    at(other.path, other.step) != m.on)
                    continue;
                if (tail == kNone || other.leaves > at(w.movers, tail).leaves) tail = id;
            }
        }
    }
    carry(m, kNone);
    if (m.vehicle != kNone && m.to.kind == PlaceKind::Space && at(taken_, m.to.id) == m.vehicle) at(taken_, m.to.id) = kNone;
    m.active = false;
    ++m.generation;
    m.path.clear();
    m.trafficMotion.clear();
    m.swerves.clear();
    m.priority = false;
    w.freeMovers.push_back(mover);
}

/// Stops a vehicle where it is now. It stays there until somebody drives it away or a recovery truck fetches it.
void Simulation::haltVehicle(Id vehicle) {
    Vehicle& v = at(w.vehicles, vehicle);
    if (v.mover == kNone) return;
    Mover& m = at(w.movers, v.mover);
    if (w.now <= m.entered && (m.stage == Stage::Depart || m.stage == Stage::Direct)) { // has not left yet
        const Place back = v.place;
        stopMover(v.mover);
        v.mover = kNone;
        return putVehicle(v, back);
    }
    Place here{PlaceKind::Point, m.node, 0, 0, 0};
    moverPosition(m, here.x, here.y, here.heading);
    const Id street = m.stage == Stage::Network && m.mode == TravelMode::Drive ? m.on : kNone, from = m.node;
    if (m.stage == Stage::Network && m.step < sizeOf(m.path)) {
        const Edge& e = at(w.edges, at(m.path, m.step));
        const Id far = e.from == m.node ? e.to : e.from;
        const auto away = [&](Id n) { return std::hypot(at(w.nodes, n).x - here.x, at(w.nodes, n).y - here.y); };
        if (away(far) < away(m.node)) here.id = far;
    }
    stopMover(v.mover);
    v.mover = kNone;
    putVehicle(v, here);
    if (street != kNone && at(w.edges, street).kind != RoadKind::Water) brakeFor(vehicle, street, from);
}

void Simulation::moverArrived(Id mover) {
    const Mover m = at(w.movers, mover);
    if (m.vehicle != kNone) {
        Vehicle& v = at(w.vehicles, m.vehicle);
        v.mover = kNone;
        stopMover(mover);
        putVehicle(v, m.to);
    } else {
        stopMover(mover);
    }
    switch (m.kind) {
    case MoverKind::Civilian:
    case MoverKind::Officer:
        legDone(m);
        break;
    case MoverKind::Unit:
        at(w.units, m.owner).mover = kNone;
        at(w.units, m.owner).node = m.target;
        unitArrived(m.owner);
        break;
    case MoverKind::Bus:
    case MoverKind::Delivery:
    case MoverKind::Vessel: {
        auto& list = m.kind == MoverKind::Bus ? w.buses : m.kind == MoverKind::Delivery ? w.vans : w.vessels;
        ServiceVehicle& s = at(list, m.owner);
        s.mover = kNone;
        s.node = m.target;
        ++s.served;
        const SimTime dwell = m.kind == MoverKind::Bus ? 45 : rng(Stream::Traffic).between(10, 30) * kMinute;
        if (m.kind == MoverKind::Delivery) at(w.districts, at(w.nodes, m.target).district).commerce += 1;
        schedule(w.now + dwell, EventType::ServiceNext, m.owner, static_cast<Id>(m.kind));
        break;
    }
    case MoverKind::Works:
        towArrived(m.owner);
        break;
    case MoverKind::Count:
        break;
    }
}

// The same authoritative distance drives position and the odometer. Stationary
// waits add no distance, and a cancelled trip pays only for its elapsed travel.
double Simulation::distanceAlong(const Mover& m, double length) const {
    if (!m.trafficMotion.empty()) return std::clamp(trafficDistance(m.trafficMotion, static_cast<double>(w.now)), 0.0, length);
    return m.leaves > m.entered
               ? clamp01(static_cast<double>(w.now - m.entered) / static_cast<double>(m.leaves - m.entered)) * length
               : length;
}

void Simulation::recordTravel(const Mover& m) {
    if (m.vehicle == kNone || m.distancePrepaid) return;
    const double metres = distanceAlong(m, trackOf(m).length());
    Vehicle& v = at(w.vehicles, m.vehicle);
    v.metres += metres;
    v.condition = std::max(0.05, v.condition - metres * 2e-8);
}

void Simulation::moverPosition(const Mover& m, double& x, double& y, double& heading, double* z) const {
    const Track t = trackOf(m);
    if (!m.swerves.empty()) {
        const double along = distanceAlong(m, t.length());
        double slope = 0;
        const double aside = asideAt(m.swerves, along, &slope);
        lanePosition(m, t, x, y, heading, z);
        x -= aside * std::sin(heading), y += aside * std::cos(heading);
        heading += slope;
        return;
    }
    lanePosition(m, t, x, y, heading, z);
}

void Simulation::lanePosition(const Mover& m, const Track& t, double& x, double& y, double& heading, double* z) const {
    const int count = sizeOf(t.p);
    x = t.p[0].x;
    y = t.p[0].y;
    if (z) *z = t.p[0].z;
    heading = 0;
    double left = distanceAlong(m, t.length());
    for (int kk = 1; kk < count; ++kk) {
        const size_t k = static_cast<size_t>(kk);
        const double dx = t.p[k].x - t.p[k - 1].x, dy = t.p[k].y - t.p[k - 1].y, d = trackSegmentLength(dx, dy);
        if (d < 1e-6) continue;
        const double f = std::min(1.0, left / d);
        x = lerp(t.p[k - 1].x, t.p[k].x, f);
        y = lerp(t.p[k - 1].y, t.p[k].y, f);
        if (z) *z = lerp(t.p[k - 1].z, t.p[k].z, f);
        heading = std::atan2(dy, dx);
        // Drivers reverse into and out of a space when its marking says so.
        const bool first = kk == 1 && m.stage != Stage::Arrive && m.stage != Stage::Network,
                   final = kk == count - 1 && m.stage != Stage::Depart && m.stage != Stage::Network;
        if (m.vehicle != kNone && (first || final)) {
            const Place& p = first ? m.from : m.to;
            if (p.kind == PlaceKind::Space) {
                const double h = at(parking_->spaces, p.id).heading;
                if (std::cos(h) * dx + std::sin(h) * dy < -0.2 * d) heading = h;
            }
        }
        if (left <= d) return;
        left -= d;
    }
}

void Simulation::createServices() {
    Rng& r = rng(Stream::Traffic);
    for (const auto& d : w.districts) {
        for (int i = 0; i < w.scenario.tuning.busesPerDistrict; ++i) {
            ServiceVehicle s;
            s.district = d.id;
            for (int k = 0; k < 6; ++k) s.stops.push_back(at(d.roadNodes, r.index(sizeOf(d.roadNodes))));
            s.node = s.stops[0];
            w.buses.push_back(s);
            schedule(5 * kHour + i * 12 * kMinute, EventType::ServiceNext, sizeOf(w.buses) - 1, static_cast<Id>(MoverKind::Bus));
        }
        for (size_t i = 0; i < d.waterNodes.size() / 3; ++i) {
            ServiceVehicle s;
            s.district = d.id;
            s.stops = d.waterNodes;
            s.node = d.waterNodes[i];
            w.vessels.push_back(s);
            schedule(4 * kHour + static_cast<SimTime>(i) * 40 * kMinute, EventType::ServiceNext, sizeOf(w.vessels) - 1,
                     static_cast<Id>(MoverKind::Vessel));
        }
    }
    for (int i = 0; i < w.scenario.tuning.deliveryVans; ++i) {
        ServiceVehicle s;
        s.district = r.index(sizeOf(w.districts));
        s.node = at(w.districts, s.district).roadNodes[0];
        w.vans.push_back(s);
        schedule(6 * kHour + i * 7 * kMinute, EventType::ServiceNext, i, static_cast<Id>(MoverKind::Delivery));
    }
}

void Simulation::serviceNext(MoverKind kind, Id index) {
    Rng& r = rng(Stream::Traffic);
    auto& list = kind == MoverKind::Bus ? w.buses : kind == MoverKind::Delivery ? w.vans : w.vessels;
    const SimTime hour = w.now % kDay / kHour;
    if (kind != MoverKind::Vessel && hour < 5) { // overnight pause
        schedule(w.now - w.now % kDay + 5 * kHour + index * kMinute, EventType::ServiceNext, index, static_cast<Id>(kind));
        return;
    }
    ServiceVehicle& s = at(list, index);
    Vehicle& v = at(w.vehicles, s.vehicle);
    if (v.status != VehicleStatus::Available) { // damaged: the round goes on once it is mended
        strand(v.id);
        schedule(w.now + 6 * kHour, EventType::ServiceNext, index, static_cast<Id>(kind));
        return;
    }
    Place to{PlaceKind::Node, kNone};
    if (kind == MoverKind::Bus) {
        s.next = (s.next + 1) % static_cast<int>(s.stops.size());
        to.id = at(s.stops, s.next);
    } else if (kind == MoverKind::Vessel) {
        to.id = at(s.stops, r.index(sizeOf(s.stops)));
    } else {
        const District& d = at(w.districts, r.index(sizeOf(w.districts)));
        const Id b = d.buildings.empty() ? kNone : at(d.buildings, r.index(sizeOf(d.buildings)));
        to.id = b == kNone ? d.roadNodes[0] : at(w.buildings, b).node;
        if (const Id space = findSpace(v, b, to.id, false); space != kNone) to = {PlaceKind::Space, space};
    }
    const Id mover =
        startMover(kind, index, v.place, to, TravelMode::Drive, kind == MoverKind::Bus ? 0.8 : 1.0, false, 0, s.vehicle);
    at(list, index).mover = mover;
}

Id Simulation::addServiceVehicle(VehicleKind kind, Id home, const std::string& callsign) {
    Vehicle v;
    v.id = sizeOf(w.vehicles);
    v.home = home;
    v.kind = kind;
    v.callsign = callsign;
    v.condition = 0.7 + 0.3 * static_cast<double>(v.id * 37 % 100) / 100;
    v.lastService = w.now;
    w.vehicles.push_back(v);
    return v.id;
}

// --- Recovery trucks --------------------------------------------------------------------------------------------------------

namespace {
enum Tow { Idle, Fetching, Loading, Hauling, Unloading, GoingHome }; ///< ServiceVehicle::next of a recovery truck
} // namespace

bool Simulation::atBase(const Vehicle& v) const {
    if (isAircraft(v.kind)) {
        const Aircraft* a = aircraftOf(v.id);
        return a && a->phase == FlightPhase::Parked && a->site == a->pad;
    }
    if (v.place.kind == PlaceKind::Space) {
        const bool leaving = v.mover != kNone && w.now >= at(w.movers, v.mover).entered;
        return !leaving && (v.place.id == v.bay || at(parking_->spaces, v.place.id).building == v.home ||
                            (v.bay == kNone && at(parking_->spaces, v.place.id).node == at(w.buildings, v.home).node));
    }
    return v.mover == kNone && v.place.kind == PlaceKind::Point && (isVessel(v.kind) || v.bay == kNone) &&
           v.place.id == homeNode(v);
}

/// Calls a recovery truck for a vehicle that cannot leave by itself.
void Simulation::strand(Id vehicle) {
    const Vehicle& v = at(w.vehicles, vehicle);
    if (isAircraft(v.kind)) return aircraftStranded(vehicle);
    if (isVessel(v.kind) || atBase(v) || v.place.kind == PlaceKind::None || v.place.kind == PlaceKind::Vehicle) return;
    if (std::count(w.towQueue.begin(), w.towQueue.end(), vehicle)) return;
    for (const auto& t : w.tows)
        if (t.job == vehicle) return;
    w.towQueue.push_back(vehicle);
    sendTows();
}

void Simulation::sendTows() {
    for (Id k = 0; k < sizeOf(w.tows) && !w.towQueue.empty(); ++k) {
        ServiceVehicle& t = at(w.tows, k);
        if (t.next != Idle && t.next != GoingHome) continue;
        if (at(w.vehicles, t.vehicle).status != VehicleStatus::Available) continue;
        t.job = w.towQueue.front();
        w.towQueue.erase(w.towQueue.begin());
        haltVehicle(t.vehicle);
        t.next = Fetching;
        t.mover = startMover(MoverKind::Works, k, at(w.vehicles, t.vehicle).place,
                             {PlaceKind::Node, nodeOf(at(w.vehicles, t.job).place)}, TravelMode::Drive, 1, false, 5 * kMinute,
                             t.vehicle);
    }
}

void Simulation::towArrived(Id truck) {
    ServiceVehicle& t = at(w.tows, truck);
    t.mover = kNone;
    t.node = nodeOf(at(w.vehicles, t.vehicle).place);
    if (t.next == GoingHome) {
        t.next = Idle;
        return;
    }
    t.next = t.next == Fetching ? Loading : Unloading;
    schedule(w.now + (t.next == Loading ? 9 : 6) * kMinute, EventType::TowNext, truck);
}

void Simulation::towNext(Id truck) {
    ServiceVehicle& t = at(w.tows, truck);
    Vehicle& lorry = at(w.vehicles, t.vehicle);
    if (t.next == Loading) {
        Vehicle& v = at(w.vehicles, t.job);
        if (v.mover != kNone || v.place.kind != PlaceKind::Point) { // gone without help
            t.next = Unloading;
            t.job = kNone;
        } else {
            putVehicle(v, {PlaceKind::Vehicle, t.vehicle});
            v.history.push_back("Day " + std::to_string(w.now / kDay) + ": recovered by " + lorry.callsign);
            t.next = Hauling;
            t.mover = startMover(MoverKind::Works, truck, lorry.place, {PlaceKind::Node, at(w.buildings, v.home).node},
                                 TravelMode::Drive, 0.8, false, 0, t.vehicle);
            return;
        }
    }
    if (t.next != Unloading) return;
    if (t.job != kNone) {
        Vehicle& v = at(w.vehicles, t.job);
        const Id space = findSpace(v, v.home, at(w.buildings, v.home).node, true);
        putVehicle(v, space == kNone ? kerbAt(t.node, kNone, vehicleLength(v.kind)) : Place{PlaceKind::Space, space});
        ++t.served;
    }
    t.job = kNone;
    t.next = GoingHome;
    if (!w.towQueue.empty()) return sendTows();
    const Id space = findSpace(lorry, lorry.home, at(w.buildings, lorry.home).node, true);
    t.mover =
        startMover(MoverKind::Works, truck, lorry.place,
                   space == kNone ? Place{PlaceKind::Node, at(w.buildings, lorry.home).node} : Place{PlaceKind::Space, space},
                   TravelMode::Drive, 1, false, 0, t.vehicle);
}

void Simulation::trafficDay() {
    double pressure = 0, roads = 0;
    for (auto& e : w.edges) {
        if (e.kind == RoadKind::Water) continue;
        const double use = e.dayVolume / (e.capacity * 100);
        e.condition = std::max(0.05, e.condition - 0.00015 - 0.0004 * std::min(use, 2.0));
        e.volumeTrend = lerp(e.volumeTrend, e.dayVolume, 0.2);
        pressure += std::min(use, 2.0);
        roads += 1;
        e.dayVolume = 0;
    }
    w.today.congestion = roads > 0 ? pressure / roads : 0;
}

} // namespace metro
