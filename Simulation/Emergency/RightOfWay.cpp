// SPDX-License-Identifier: Apache-2.0
// How drivers use the road: within the limits of their vehicle, with regard for people on foot, for what stands in the way and
// for crews with blue lights.
#include "Institutions/Fleet.h"
#include "Transportation/LaneMotion.h"
#include "World/Simulation.h"
#include "World/Street.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr SimTime kCrossingSeconds = 6; ///< that somebody on foot needs for a road
constexpr double kGap = 2;              ///< metres between two vehicles in a queue
constexpr double kResponseTop = 42;     ///< m/s on blue lights, however clear the avenue
VehicleKind kindOf(const World& w, const Mover& m) {
    return m.vehicle == kNone ? VehicleKind::Sedan : at(w.vehicles, m.vehicle).kind;
}
/// The older cities keep the pace that they have always had.
double hurry(const World& w, const Mover& m, double top) { return m.priority && w.society.enabled ? kResponseTop : top; }
/// The direction of travel at an end of a road, as a unit vector.
Point2 wayAt(const World& w, const Edge& e, Id from, bool leaving) {
    const bool back = e.from != from;
    Point2 p{at(w.nodes, e.from).x, at(w.nodes, e.from).y}, q{at(w.nodes, e.to).x, at(w.nodes, e.to).y};
    if (const int n = sizeOf(e.points); n > 1) {
        const int i = back == leaving ? n - 1 : 1;
        p = {at(e.points, i - 1).x, at(e.points, i - 1).y}, q = {at(e.points, i).x, at(e.points, i).y};
    }
    const double d = trackSegmentLength(q.x - p.x, q.y - p.y) * (back ? -1 : 1);
    return d == 0 ? Point2{1, 0} : Point2{(q.x - p.x) / d, (q.y - p.y) / d};
}
/// Stretches the future part of a plan so that it ends at `release`; a longer wait becomes a stop at the end instead.
/// `exact`: never squeezes it. The older cities keep the timing that they have always had.
void fitTo(std::vector<TrafficKnot>& plan, size_t first, double release, double& end, const auto& again, bool exact) {
    const double begin = plan[first - 1].time;
    if (release - plan.back().time > 0.25 * (plan.back().time - begin) + 1 && end > 0) {
        const std::vector<TrafficKnot> rolling = plan;
        const double pace = end;
        plan.resize(first);
        end = 0;
        again();
        if (exact && plan.back().time > release) { // no time to stop: rolls up more slowly
            plan = rolling;
            end = pace * (plan.back().time - begin) / (release - begin);
        }
    }
    const double arrival = plan.back().time;
    if (end > 0 || release - arrival < 1) { // also a little sooner: stopping takes longer than rolling on
        const double k = (release - begin) / (arrival - begin);
        for (size_t i = first; i < plan.size(); ++i) plan[i].time = begin + (plan[i].time - begin) * k;
        plan.back().time = release;
    } else {
        plan.push_back({release, plan.back().metres});
    }
}
/// After a plan was made slower: when its driver reaches the end of the road.
SimTime arrivalOf(const std::vector<TrafficKnot>& plan, SimTime least) {
    return std::max(least, static_cast<SimTime>(std::ceil(plan.back().time - 1e-9)));
}
/// Waits at the end of the road until `release`.
void holdUntil(Mover& m, SimTime release) {
    const double end = static_cast<double>(release), metres = m.trafficMotion.back().metres;
    if (end - m.trafficMotion.back().time > 1) m.pace = 0;
    if (end > m.trafficMotion.back().time) m.trafficMotion.push_back({end, metres});
    m.leaves = release;
}
double roomAside(const Edge& e, Id from) { ///< between the lane and what stands at the kerb
    if (!e.points.empty()) {
        const int side = e.from == from ? 0 : 1;
        return std::clamp(roadColumn(e, e.length / 2, true, side) - roadColumn(e, e.length / 2, false, side) - 1.1, 0.0, 1.8);
    }
    return std::clamp(roadWidth(e.kind) / 2 - laneOffset(e.kind) - 1.1 - (e.kind <= RoadKind::Arterial ? 2.0 : 0.0), 0.0, 1.8);
}
int lanesAhead(const Edge& e, Id from) {
    if (!e.points.empty()) return e.lanes[e.from == from ? 0 : 1];
    return e.kind == RoadKind::Highway ? 2 : 1;
}
} // namespace

double Simulation::surface() const {
    return w.weather == Weather::Snow ? 0.4 : w.weather == Weather::Storm ? 0.6 : w.weather == Weather::Rain ? 0.75 : 1;
}

double Simulation::cornerPace(const Mover& m) const {
    const Edge& e = at(w.edges, at(m.path, m.step));
    const Id far = e.from == m.node ? e.to : e.from;
    if (m.step + 1 >= sizeOf(m.path)) return 5.5;
    const Edge& next = at(w.edges, at(m.path, m.step + 1));
    const Point2 a = wayAt(w, e, m.node, false), b = wayAt(w, next, far, true);
    const double c = std::clamp(a.x * b.x + a.y * b.y, -1.0, 1.0);
    const physics::VehicleSpec s = vehicleSpec(kindOf(w, m));
    const double free = std::min({next.speed * m.speedFactor, s.top, hurry(w, m, s.top)});
    if (c > 0.97) return free;
    const double radius = 9 / std::sqrt((1 - c) / std::max(0.05, 1 + c));
    // Nobody drives at the limit with passengers or a load. A crew in a hurry goes closer to it.
    return std::min(free, physics::cornerSpeed(s, radius, surface() * (m.priority ? 0.65 : 0.35)));
}

/// Out of a parking space, into one, or along a street without passing a junction.
void Simulation::planStroll(Mover& m) {
    double pace = m.mode == TravelMode::Drive ? 5.5 * m.speedFactor : m.mode == TravelMode::Walk ? 1.4 : 3;
    const double metres = trackOf(m).length();
    if (m.mode == TravelMode::Drive && metres > 60) { // a long way down an imported road, not a turn into a side street
        const Id edge = accessOf(m.stage == Stage::Arrive ? m.to : m.from).edge;
        if (edge != kNone && !at(w.edges, edge).points.empty())
            pace = std::max(pace, metres / (60 / pace + (metres - 60) / (at(w.edges, edge).speed * m.speedFactor)));
    }
    m.trafficMotion.clear();
    if (m.mode != TravelMode::Drive || metres < 0.05 || (m.vehicle != kNone && isVessel(at(w.vehicles, m.vehicle).kind))) {
        m.leaves = m.entered + std::max<SimTime>(1, static_cast<SimTime>(metres / pace + 0.5));
        return;
    }
    const physics::VehicleSpec s = vehicleSpec(kindOf(w, m));
    const double most = w.society.enabled ? s.top * 0.9 : pace * 1.3; // a fast road does not make a heavy engine faster
    pace = std::min(pace, most);
    Stretch drive;
    drive.cruise = std::min(pace * 1.3, most); // makes up for getting going and slowing down
    drive.start = m.stage == Stage::Arrive ? std::min(m.pace, drive.cruise) : 0;
    drive.end = m.stage == Stage::Depart ? pace : 0;
    drive.gain = s.drive * (m.priority ? 0.9 : 0.6), drive.brake = s.brake;
    const double begin = static_cast<double>(m.entered);
    m.trafficMotion.push_back({begin, 0});
    m.pace = driveTraffic(m.trafficMotion, metres, drive);
    m.leaves = m.entered + std::max<SimTime>(1, static_cast<SimTime>(std::ceil(m.trafficMotion.back().time - begin)));
    double end = 0;
    fitTo(m.trafficMotion, 1, static_cast<double>(m.leaves), end, [] {}, w.society.enabled);
}

/// Plans the way along a road and books the crossing of the junction at its end.
void Simulation::driveEdge(Id mover, double seconds) {
    Mover& m = at(w.movers, mover);
    const Id edge = at(m.path, m.step);
    Edge& e = at(w.edges, edge);
    const Id far = e.from == m.node ? e.to : e.from;
    const VehicleKind kind = kindOf(w, m);
    const physics::VehicleSpec s = vehicleSpec(kind);
    const double length = trackOf(m).length();
    EmergencyState& state = w.emergency;

    // Whoever was out of their lane at the end of the last stretch comes back to it now.
    std::vector<Swerve> swerves;
    for (const auto& q : m.swerves)
        if (q.to > m.swervesOver) swerves.push_back({q.from - m.swervesOver, q.to - m.swervesOver, q.aside});
    m.swerves = std::move(swerves);
    m.swervesOver = length;

    Stretch drive;
    drive.start = m.pace;
    drive.cruise = std::min({length / std::max(1.0, seconds), s.top * 0.9, hurry(w, m, s.top)});
    drive.gain = s.drive * (m.priority ? 0.9 : 0.6);
    drive.brake = std::min(s.brake * (m.priority ? 1.4 : 1.0), s.emergency * surface() * 0.8);
    double end = cornerPace(m);
    const bool lights = signalised(w, far), stop = at(w.nodes, far).control == Control::Stop;

    // Something stands in the lane: wait behind it for a gap in the oncoming traffic, then go round.
    m.obstructionDelay = m.priority ? 0 : obstructionDelay(edge, m.node);
    double halt = -1;
    if (stationaryObstructions(edge, m.node) > 0) {
        const RoadClearance ahead = roadClearance(edge, m.node, kind, m.vehicle);
        for (const auto& c : ahead.contacts) {
            const double at_ = length - ahead.length + c.distance;
            const double past = at_ + s.length + vehicleLength(at(w.vehicles, c.vehicle).kind);
            if (halt < 0) halt = std::max(0.0, at_ - 14);
            m.swerves.push_back({at_ - 13, past + 13, -std::min(2.7, s.width / 2 + 1.3)});
        }
        if (halt < 0) halt = length * 0.4;
    }
    size_t tail = 1;
    const double begin = static_cast<double>(w.now);
    m.trafficMotion.assign(1, {begin, 0});
    if (halt >= 0) {
        Stretch up = drive;
        up.end = m.obstructionDelay ? 0 : 7;
        drive.start = driveTraffic(m.trafficMotion, halt, up);
        if (m.obstructionDelay) {
            m.trafficMotion.push_back({m.trafficMotion.back().time + static_cast<double>(m.obstructionDelay), halt});
            drive.start = 0;
        }
        tail = m.trafficMotion.size();
    }
    const double rest = length - std::max(0.0, halt);
    const auto plan = [&] {
        drive.end = end;
        end = driveTraffic(m.trafficMotion, rest, drive);
    };
    const int axis = !lights            ? 0
                     : e.points.empty() ? signalAxis(at(w.nodes, m.node), at(w.nodes, far))
                                        : e.axis[e.from == m.node ? 0 : 1];
    plan();
    const auto arrival = [&] { return std::max(w.now + 1, static_cast<SimTime>(std::ceil(m.trafficMotion.back().time - 1e-9))); };
    if (m.priority && (stop || (lights && nextSignalGreen(far, axis, arrival()) != arrival())) && end > 5) {
        end = 5; // past the red light, but ready to stop
        m.trafficMotion.resize(tail);
        plan();
        ++state.stats.priorityCrossings;
    }
    SimTime ready = arrival();
    if (!lights) {
        bool waited = false;
        auto& list = state.crossings;
        list.erase(std::remove_if(list.begin(), list.end(), [&](const Pedestrian& c) { return c.t + kCrossingSeconds < w.now; }),
                   list.end());
        for (const auto& c : list)
            if (c.node == far && ready > c.t - 2 && ready < c.t + kCrossingSeconds) ready = c.t + kCrossingSeconds, waited = true;
        state.stats.pedestrianStops += waited;
    }
    const SimTime free = ready;
    if (m.priority) {
        m.leaves = ready;
        fitTo(m.trafficMotion, tail, static_cast<double>(m.leaves), end, plan, w.society.enabled);
        m.trafficDelay = 0;
        m.pace = end;
        makeWay(mover);
        clearJunction(far, edge, m.leaves);
        schedule(m.leaves, EventType::MoverStep, mover, m.generation);
        return;
    }
    if (halt < 0 && overtake(mover, ready)) return;
    m.leaves = reserveTrafficRelease(w, edge, m.node, ready);
    m.trafficDelay = m.leaves - free;
    fitTo(m.trafficMotion, tail, static_cast<double>(m.leaves), end, plan, w.society.enabled);
    m.pace = end;
    Id& last = e.trafficTail[e.from == m.node ? 0 : 1];
    // Movers are recycled; validate that this is still the predecessor on this directed stretch.
    if (last != kNone && last != mover && last < sizeOf(w.movers)) {
        const Mover& lead = at(w.movers, last);
        if (lead.active && lead.stage == Stage::Network && lead.mode == TravelMode::Drive && lead.on == m.on &&
            lead.node == m.node && lead.step < sizeOf(lead.path) && at(lead.path, lead.step) == m.on && lead.leaves < m.leaves &&
            lead.leaves > w.now) {
            const double gap = (s.length + vehicleLength(kindOf(w, lead))) * 0.5 + kGap;
            if (lead.trafficMotion.empty()) {
                // An active pre-v7 mover keeps its legacy linear trajectory on loading.
                const std::vector<TrafficKnot> legacy{{static_cast<double>(lead.entered), 0},
                                                      {static_cast<double>(lead.leaves), trackOf(lead).length()}};
                m.trafficMotion = followTrafficMotion(m.trafficMotion, legacy, gap);
            } else {
                m.trafficMotion = followTrafficMotion(m.trafficMotion, lead.trafficMotion, gap);
            }
            if (limitTrafficSpeed(m.trafficMotion, s.top)) {
                const SimTime arrives = arrivalOf(m.trafficMotion, m.leaves);
                holdUntil(m, arrives > m.leaves ? reserveTrafficRelease(w, edge, m.node, arrives) : m.leaves);
                m.trafficDelay = m.leaves - free;
            }
        }
    }
    last = mover;
    schedule(m.leaves, EventType::MoverStep, mover, m.generation);
}

std::vector<Id> Simulation::onStretch(Id edge, Id from) const {
    std::vector<Id> out;
    for (Id id = 0; id < sizeOf(w.movers); ++id) {
        const Mover& m = at(w.movers, id);
        if (m.active && m.stage == Stage::Network && m.mode == TravelMode::Drive && m.on == edge && m.node == from &&
            m.step < sizeOf(m.path) && at(m.path, m.step) == edge && m.leaves > w.now && !m.trafficMotion.empty())
            out.push_back(id);
    }
    std::sort(out.begin(), out.end(), [&](Id a, Id b) {
        const SimTime p = at(w.movers, a).leaves, q = at(w.movers, b).leaves;
        return p != q ? p < q : a < b;
    });
    return out;
}

/// Gives the drivers on a stretch their new plans, and whoever is behind them as well. What they have done until now stays.
void Simulation::restream(Id edge, Id from, const std::vector<Order>& orders) {
    if (orders.empty()) return;
    Edge& e = at(w.edges, edge);
    const size_t direction = e.from == from ? 0 : 1;
    const Id far = direction == 0 ? e.to : e.from;
    const bool lights = signalised(w, far);
    const int axis = !lights ? 0 : e.points.empty() ? signalAxis(at(w.nodes, from), at(w.nodes, far)) : e.axis[direction];
    const double now = static_cast<double>(w.now);
    const Mover* before = nullptr;
    bool changed = false;
    for (Id id : onStretch(edge, from)) {
        Mover& m = at(w.movers, id);
        if (m.priority) continue; // others make room for them, not the other way round
        const auto order = std::find_if(orders.begin(), orders.end(), [&](const Order& o) { return o.mover == id; });
        const bool told = order != orders.end();
        if (!told && !changed) {
            before = &m;
            continue;
        }
        const physics::VehicleSpec s = vehicleSpec(kindOf(w, m));
        SimTime least = m.leaves;
        if (told) least = std::max(least, order->notBefore);
        if (before) least = std::max(least, before->leaves + kTrafficHeadway);
        if (told || least > m.leaves) {
            const double length = m.trafficMotion.back().metres, here = trafficDistance(m.trafficMotion, now);
            std::vector<TrafficKnot> plan;
            for (const auto& k : m.trafficMotion)
                if (k.time < now) plan.push_back(k);
            Stretch drive;
            drive.start = trafficSpeed(m.trafficMotion, now);
            if (plan.empty() || plan.back().time < now) plan.push_back({now, here});
            drive.cruise = std::max(4.0, std::min(e.speed, s.top * 0.9));
            drive.gain = s.drive * 0.6, drive.brake = s.brake;
            double place = here;
            if (told && order->halt >= 0) {
                const double metres = std::max(0.0, order->halt - here);
                Stretch up = drive;
                up.end = 0, up.brake = s.emergency * surface();
                if (metres >= 0.05) driveTraffic(plan, metres, up), place = here + metres;
                if (order->resume > plan.back().time) plan.push_back({order->resume, place});
                drive.start = 0;
            }
            double end = std::min(cornerPace(m), drive.cruise);
            const size_t first = plan.size();
            const auto rest = [&] {
                drive.end = end;
                end = driveTraffic(plan, length - place, drive);
            };
            rest();
            SimTime release = std::max(least, static_cast<SimTime>(std::ceil(plan.back().time - 1e-9)));
            release = std::max(release, w.now + 1);
            if (lights) release = nextSignalGreen(far, axis, release);
            if (plan.size() > first) {
                fitTo(plan, first, static_cast<double>(release), end, rest, w.society.enabled);
            } else { // already at the line
                end = 0;
                if (plan.back().time < static_cast<double>(release)) plan.push_back({static_cast<double>(release), length});
            }
            m.pace = end;
            m.trafficMotion = std::move(plan);
            if (told) m.swerves.insert(m.swerves.end(), order->swerves.begin(), order->swerves.end());
            m.trafficDelay += release - m.leaves;
            m.leaves = release;
            ++m.generation;
            schedule(m.leaves, EventType::MoverStep, id, m.generation);
            changed = true;
        }
        if (before && changed) {
            m.trafficMotion = followTrafficMotion(m.trafficMotion, before->trafficMotion,
                                                  (s.length + vehicleLength(kindOf(w, *before))) / 2 + kGap);
            if (limitTrafficSpeed(m.trafficMotion, s.top)) {
                const SimTime had = m.leaves;
                SimTime arrives = arrivalOf(m.trafficMotion, had);
                if (lights && arrives > had) arrives = nextSignalGreen(far, axis, arrives);
                holdUntil(m, arrives);
                m.trafficDelay += arrives - had;
                if (arrives > had) schedule(m.leaves, EventType::MoverStep, id, ++m.generation);
            }
        }
        before = &m;
        e.trafficNext[direction] = std::max(e.trafficNext[direction], m.leaves + kTrafficHeadway);
        if (lights) {
            SimTime& next = at(w.nodes, far).signalNext[static_cast<size_t>(axis)];
            next = std::max(next, m.leaves + kTrafficHeadway);
        }
    }
}

void Simulation::makeWay(Id unit) {
    Mover& p = at(w.movers, unit);
    const Id edge = p.on, from = p.node;
    Edge& e = at(w.edges, edge);
    const Id far = e.from == from ? e.to : e.from;
    const physics::VehicleSpec own = vehicleSpec(kindOf(w, p));
    const double length = p.trafficMotion.back().metres, room = roomAside(e, from), now = static_cast<double>(w.now);
    const bool wide = lanesAhead(e, from) > 1;
    const auto left = [&](const Mover& m, double t) {
        return m.trafficMotion.back().metres - trafficDistance(m.trafficMotion, t);
    };
    std::vector<Order> same, other;
    const std::vector<Id> ahead = onStretch(edge, from), oncoming = e.oneWay() ? std::vector<Id>{} : onStretch(edge, far);
    for (auto it = ahead.rbegin(); it != ahead.rend(); ++it) { // the last one is met first
        if (*it == unit) continue;
        const Mover& m = at(w.movers, *it);
        const physics::VehicleSpec s = vehicleSpec(kindOf(w, m));
        const double gap = (own.length + s.length) / 2 + kGap;
        double meets = -1;
        for (double t = now; t < std::min(p.trafficMotion.back().time, static_cast<double>(m.leaves)); t += 0.5)
            if (left(p, t) < left(m, t) + gap) {
                meets = t;
                break;
            }
        if (meets < 0) continue;
        const double here = trafficDistance(m.trafficMotion, now), v = trafficSpeed(m.trafficMotion, now);
        const double end = m.trafficMotion.back().metres, stand = std::min(end, here + v * v / (2 * s.brake));
        const double passes = length - (end - stand); // on the crew's own stretch
        const double needed = (own.width + s.width) / 2 + 0.4 - (v > 3 ? room : 0);
        // Where there is no lane beside them, the crew needs the other side of the road to be free.
        bool blocked = m.priority;
        const double from_ = passes - gap - 12, to_ = passes + gap + 12;
        if (!wide && !blocked)
            for (Id q : oncoming) {
                const Mover& o = at(w.movers, q);
                for (double t = trafficTime(p.trafficMotion, from_); t < trafficTime(p.trafficMotion, to_) + 0.5; t += 0.5)
                    if (t < static_cast<double>(o.leaves) &&
                        std::abs(left(p, t) - trafficDistance(o.trafficMotion, t)) < gap + 4 && room < 0.8)
                        blocked = true;
            }
        if (blocked) { // stays behind, and comes past at the next opportunity
            const SimTime after = std::max(p.leaves, m.leaves + 2);
            if (after > p.leaves) p.trafficMotion.push_back({static_cast<double>(after), length}), p.leaves = after, p.pace = 0;
            p.trafficMotion = followTrafficMotion(p.trafficMotion, m.trafficMotion, gap);
            if (limitTrafficSpeed(p.trafficMotion, own.top)) holdUntil(p, arrivalOf(p.trafficMotion, p.leaves));
            break;
        }
        const double gone = trafficTime(p.trafficMotion, std::min(length, passes + gap)) + 1;
        Order o;
        o.mover = *it, o.halt = stand, o.resume = gone;
        if (v > 3 && room > 0.1) o.swerves.push_back({here, stand + 14, room});
        same.push_back(std::move(o));
        p.swerves.push_back({from_, to_, -needed});
        ++w.emergency.stats.yields;
    }
    for (Id q : oncoming) { // slow down and keep to the side
        const Mover& o = at(w.movers, q);
        if (o.priority || p.swerves.empty() || room < 0.1) continue;
        const double here = trafficDistance(o.trafficMotion, now), v = trafficSpeed(o.trafficMotion, now);
        if (v <= 3) continue;
        const double stand = std::min(o.trafficMotion.back().metres, here + v * v / (2 * vehicleSpec(kindOf(w, o)).brake));
        const double meets = trafficTime(p.trafficMotion, std::clamp(length - stand, 0.0, length));
        if (meets <= now) continue;
        Order k;
        k.mover = q, k.halt = stand, k.resume = meets + 2;
        k.swerves.push_back({here, stand + 14, room});
        other.push_back(std::move(k));
        ++w.emergency.stats.yields;
    }
    restream(edge, from, same);
    if (!other.empty()) restream(edge, far, other);
}

void Simulation::clearJunction(Id node, Id edge, SimTime when) {
    for (auto& t : at(w.nodes, node).signalNext) t = std::max(t, when + kTrafficHeadway);
    for (Id e : at(w.nodes, node).edges) {
        const Edge& k = at(w.edges, e);
        if (e == edge || k.kind == RoadKind::Water) continue;
        std::vector<Order> orders;
        const Id from = k.from == node ? k.to : k.from;
        for (Id id : onStretch(e, from)) {
            const Mover& m = at(w.movers, id);
            if (m.priority || m.leaves < when - 2 || m.leaves > when + 2) continue;
            Order o;
            o.mover = id, o.notBefore = when + kTrafficHeadway;
            orders.push_back(o);
            ++w.emergency.stats.yields;
        }
        restream(e, from, orders);
    }
}

void Simulation::brakeFor(Id vehicle, Id edge, Id from) {
    const auto lane = onStretch(edge, from);
    if (lane.empty()) return;
    std::vector<Order> orders;
    const double now = static_cast<double>(w.now);
    double wait = 20;
    for (Id id : lane) {
        Mover& m = at(w.movers, id);
        const VehicleKind kind = kindOf(w, m);
        const physics::VehicleSpec s = vehicleSpec(kind);
        const RoadClearance ahead = roadClearance(edge, from, kind, m.vehicle);
        for (const auto& c : ahead.contacts) {
            if (c.vehicle != vehicle) continue;
            const double length = m.trafficMotion.back().metres, contact = length - ahead.length + c.distance;
            const double here = trafficDistance(m.trafficMotion, now), v = trafficSpeed(m.trafficMotion, now);
            if (here > contact) break; // already past it
            const double needs = v * v / (2 * s.emergency * surface());
            const double past = contact + s.length + vehicleLength(at(w.vehicles, vehicle).kind);
            const Swerve round{contact - 13, past + 13, -std::min(2.7, s.width / 2 + 1.3)};
            if (m.priority) { // goes round it at once
                m.swerves.push_back(round);
                break;
            }
            Order o;
            o.mover = id;
            o.halt = std::max(here + needs, std::min(contact - 14, here + v * v / (2 * s.brake)));
            o.halt = std::clamp(o.halt, here, length);
            o.resume = now + wait;
            o.swerves.push_back({std::min(round.from, o.halt - 1), round.to, round.aside});
            wait += 5;
            orders.push_back(std::move(o));
            w.emergency.stats.emergencyStops += v > 3;
            break;
        }
    }
    restream(edge, from, orders);
}

/// On a road with a second lane, a driver who would lose time behind a slower vehicle passes it.
bool Simulation::overtake(Id mover, SimTime ready) {
    Mover& m = at(w.movers, mover);
    const Id edge = m.on, from = m.node;
    Edge& e = at(w.edges, edge);
    const Id far = e.from == from ? e.to : e.from, last = e.trafficTail[e.from == from ? 0 : 1];
    if (last == kNone || lanesAhead(e, from) < 2 || signalised(w, far) || at(w.nodes, far).control == Control::Stop) return false;
    if (e.trafficNext[e.from == from ? 0 : 1] < ready + 2 * kTrafficHeadway) return false; // hardly worth it
    const auto lane = onStretch(edge, from);
    const Mover* follows = nullptr;
    std::vector<Swerve> passes;
    const physics::VehicleSpec own = vehicleSpec(kindOf(w, m));
    const double length = m.trafficMotion.back().metres;
    std::vector<TrafficKnot> plan = m.trafficMotion;
    double end = 0;
    fitTo(plan, 1, static_cast<double>(ready), end, [] {}, w.society.enabled);
    for (Id id : lane) {
        if (id == mover) continue;
        const Mover& o = at(w.movers, id);
        if (std::abs(static_cast<double>(o.leaves - ready)) < static_cast<double>(kTrafficHeadway)) return false;
        if (o.leaves < ready) {
            follows = &o;
            continue;
        }
        if (o.priority || !o.swerves.empty()) return false;
        const double gap = (own.length + vehicleLength(kindOf(w, o))) / 2 + kGap;
        double first = -1, over = -1;
        for (double t = static_cast<double>(w.now); t <= static_cast<double>(ready); t += 0.5) {
            const double apart =
                trafficDistance(plan, t) - length - (trafficDistance(o.trafficMotion, t) - o.trafficMotion.back().metres);
            if (first < 0 && apart > -gap) first = trafficDistance(plan, t);
            if (over < 0 && apart > gap) over = trafficDistance(plan, t);
        }
        if (first < 12 || over < 0 || over > length - 14) return false; // no room to do it here
        passes.push_back({first - 14, over + 14, -3.4});
    }
    if (passes.empty()) return false;
    if (follows)
        plan = followTrafficMotion(plan, follows->trafficMotion, (own.length + vehicleLength(kindOf(w, *follows))) / 2 + kGap);
    if (limitTrafficSpeed(plan, own.top)) return false; // cannot keep up with whoever is in front
    m.trafficMotion = std::move(plan);
    m.swerves.insert(m.swerves.end(), passes.begin(), passes.end());
    m.pace = std::max(5.0, trafficSpeed(m.trafficMotion, static_cast<double>(ready) - 0.01));
    m.leaves = ready;
    m.trafficDelay = 0;
    ++w.emergency.stats.overtakings;
    schedule(m.leaves, EventType::MoverStep, mover, m.generation);
    return true;
}

} // namespace metro
