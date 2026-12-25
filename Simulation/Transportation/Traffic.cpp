// SPDX-License-Identifier: Apache-2.0
// Network routing and movement. Every traveller moves edge by edge, so a closure is met when the traveller reaches it.
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>
#include <queue>

namespace metro {

namespace {
constexpr double kWalkSpeed = 1.4;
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

std::vector<Id> Simulation::findPath(Id from, Id to, bool water, bool emergency) const {
    std::vector<Id> path;
    if (from == to || from == kNone || to == kNone) return path;
    if (stamp_.size() != w.nodes.size()) {
        stamp_.assign(w.nodes.size(), 0);
        cost_.assign(w.nodes.size(), 0);
        prevEdge_.assign(w.nodes.size(), kNone);
        round_ = 0;
    }
    ++round_;
    const Node goal = at(w.nodes, to);
    // Admissible heuristic: no edge is faster than 27.8 m/s, and emergency vehicles at most halve the time.
    const double perMetre = (emergency ? 0.5 : 1.0) / 27.8;
    const auto estimate = [&](Id n) { return std::hypot(at(w.nodes, n).x - goal.x, at(w.nodes, n).y - goal.y) * perMetre; };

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
        if (f > base + estimate(n) + 1e-9) continue; // superseded entry
        for (Id id : at(w.nodes, n).edges) {
            const Edge& e = at(w.edges, id);
            if (e.closures > 0 || (e.kind == RoadKind::Water) != water) continue;
            const Id next = e.from == n ? e.to : e.from;
            const double c = base + (emergency ? e.length / e.speed * 0.55 : edgeSeconds(e));
            if (at(stamp_, next) == round_ && c >= at(cost_, next)) continue;
            at(stamp_, next) = round_;
            at(cost_, next) = c;
            at(prevEdge_, next) = id;
            open.push({c + estimate(next), next});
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

Id Simulation::startMover(MoverKind kind, Id owner, Id from, Id to, TravelMode mode, double speedFactor, bool water,
                          bool emergency, SimTime delay) {
    Id id;
    if (w.freeMovers.empty()) {
        id = sizeOf(w.movers);
        w.movers.emplace_back();
    } else {
        id = w.freeMovers.back();
        w.freeMovers.pop_back();
    }
    std::vector<Id> path = findPath(from, to, water, emergency);
    Mover& m = at(w.movers, id);
    m.kind = kind;
    m.owner = owner;
    m.active = true;
    m.mode = mode;
    m.speedFactor = speedFactor;
    m.path = std::move(path);
    m.step = 0;
    m.node = from;
    m.target = to;
    if (m.path.empty()) {
        // Already there, or cut off: the traveller takes a detour outside the modelled network.
        if (from != to) ++w.strandedTrips;
        m.entered = w.now;
        m.leaves = w.now + delay + (from == to ? 20 : emergency ? kDetour / 4 : kDetour);
        schedule(m.leaves, EventType::MoverStep, id, m.generation);
    } else {
        enterEdge(id, delay);
    }
    return id;
}

void Simulation::enterEdge(Id mover, SimTime delay) {
    Mover& m = at(w.movers, mover);
    Edge& e = at(w.edges, at(m.path, m.step));
    double seconds;
    if (m.mode == TravelMode::Walk)
        seconds = e.length / kWalkSpeed;
    else
        seconds = (m.kind == MoverKind::Unit && m.speedFactor > 1 ? e.length / e.speed : edgeSeconds(e)) / m.speedFactor;
    if (m.mode == TravelMode::Drive) {
        e.load += 1;
        e.dayVolume += 1;
    }
    m.entered = w.now;
    m.leaves = w.now + delay + std::max<SimTime>(1, static_cast<SimTime>(seconds + 0.5));
    schedule(m.leaves, EventType::MoverStep, mover, m.generation);
}

void Simulation::leaveEdge(Mover& m) {
    if (m.step >= static_cast<int>(m.path.size())) return;
    Edge& e = at(w.edges, at(m.path, m.step));
    if (m.mode == TravelMode::Drive) e.load = std::max(0.0, e.load - 1);
}

void Simulation::moverStep(Id mover, int generation) {
    Mover& m = at(w.movers, mover);
    if (!m.active || m.generation != generation) return;
    if (m.path.empty()) { // end of a detour or of a trip that needed no driving
        m.node = m.target;
        moverArrived(mover);
        return;
    }
    leaveEdge(m);
    const Edge& e = at(w.edges, at(m.path, m.step));
    m.node = e.from == m.node ? e.to : e.from;
    ++m.step;
    if (m.node == m.target) {
        moverArrived(mover);
        return;
    }
    if (at(w.edges, at(m.path, m.step)).closures > 0) {
        const bool emergency = m.kind == MoverKind::Unit && m.speedFactor > 1;
        std::vector<Id> path = findPath(m.node, m.target, at(w.edges, at(m.path, m.step)).kind == RoadKind::Water, emergency);
        m.path = std::move(path);
        m.step = 0;
        ++w.reroutes;
        if (m.path.empty()) {
            ++w.strandedTrips;
            m.entered = w.now;
            m.leaves = w.now + (emergency ? kDetour / 4 : kDetour);
            schedule(m.leaves, EventType::MoverStep, mover, m.generation);
            return;
        }
    }
    enterEdge(mover);
}

void Simulation::stopMover(Id mover) {
    if (mover == kNone) return;
    Mover& m = at(w.movers, mover);
    if (!m.active) return;
    leaveEdge(m);
    m.active = false;
    ++m.generation;
    m.path.clear();
    w.freeMovers.push_back(mover);
}

void Simulation::moverArrived(Id mover) {
    const MoverKind kind = at(w.movers, mover).kind;
    const Id owner = at(w.movers, mover).owner, node = at(w.movers, mover).target;
    stopMover(mover);
    switch (kind) {
    case MoverKind::Civilian: {
        Civilian& c = at(w.civilians, owner);
        c.mover = kNone;
        c.node = node;
        civilianArrived(owner);
        break;
    }
    case MoverKind::Unit:
        at(w.units, owner).mover = kNone;
        at(w.units, owner).node = node;
        unitArrived(owner);
        break;
    case MoverKind::Bus:
    case MoverKind::Delivery:
    case MoverKind::Vessel: {
        auto& list = kind == MoverKind::Bus ? w.buses : kind == MoverKind::Delivery ? w.vans : w.vessels;
        ServiceVehicle& s = at(list, owner);
        s.mover = kNone;
        s.node = node;
        ++s.served;
        const SimTime dwell = kind == MoverKind::Bus ? 45 : rng(Stream::Traffic).between(10, 30) * kMinute;
        if (kind == MoverKind::Delivery) at(w.districts, at(w.nodes, node).district).commerce += 1;
        schedule(w.now + dwell, EventType::ServiceNext, owner, static_cast<Id>(kind));
        break;
    }
    case MoverKind::Works:
    case MoverKind::Count:
        break;
    }
}

void Simulation::moverPosition(const Mover& m, double& x, double& y, double& heading) const {
    const Node& a = at(w.nodes, m.node);
    x = a.x;
    y = a.y;
    heading = 0;
    if (!m.active || m.path.empty() || m.step >= static_cast<int>(m.path.size())) return;
    const Edge& e = at(w.edges, at(m.path, m.step));
    const Node& b = at(w.nodes, e.from == m.node ? e.to : e.from);
    const double f =
        m.leaves > m.entered ? clamp01(static_cast<double>(w.now - m.entered) / static_cast<double>(m.leaves - m.entered)) : 1;
    x = lerp(a.x, b.x, f);
    y = lerp(a.y, b.y, f);
    heading = std::atan2(b.y - a.y, b.x - a.x);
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
    Id target;
    if (kind == MoverKind::Bus) {
        s.next = (s.next + 1) % static_cast<int>(s.stops.size());
        target = at(s.stops, s.next);
    } else if (kind == MoverKind::Vessel) {
        target = at(s.stops, r.index(sizeOf(s.stops)));
    } else {
        const District& d = at(w.districts, r.index(sizeOf(w.districts)));
        target = d.buildings.empty() ? d.roadNodes[0] : at(w.buildings, at(d.buildings, r.index(sizeOf(d.buildings)))).node;
    }
    const Id mover = startMover(kind, index, s.node, target, TravelMode::Drive, kind == MoverKind::Bus ? 0.8 : 1.0,
                                kind == MoverKind::Vessel, false);
    at(list, index).mover = mover;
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
