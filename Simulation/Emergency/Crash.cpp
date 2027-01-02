// SPDX-License-Identifier: Apache-2.0
// Road accidents. Two vehicles that are really on this road run into each other, or one leaves it. The rigid bodies of
// Physics/VehicleDynamics decide where they come to rest, which panels give way and how hard the people inside are shaken.
#include "Institutions/Fleet.h"
#include "Physics/DamageModel.h"
#include "Transportation/LaneMotion.h"
#include "World/Simulation.h"
#include "World/Street.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr double kCrashStep = 0.02;
constexpr double kCrashSeconds = 24; ///< seconds that a collision may take
/// Library functions differ in the last digit between systems; what is saved must not.
double settledValue(double v) { return std::round(v * 1e4) / 1e4; }
double halfTurn(double a) {
    while (a > 3.14159265358979) a -= 2 * 3.14159265358979;
    while (a < -3.14159265358979) a += 2 * 3.14159265358979;
    return a;
}
struct Crasher {
    Id mover = kNone, vehicle = kNone, civilian = kNone;
    bool back = false; ///< drives from Edge::to toward Edge::from
    physics::VehicleSpec spec{};
    physics::VehicleBody body;
    double wait = 0; ///< metres to the place where they meet
    double before = 0, change = 0, struck = 0;
    int side = 0;
    std::vector<double> track;
};
} // namespace

void Simulation::emergencyFound() {
    w.emergency.schema = kEmergencySchema;
    w.emergency.rng = Rng{w.seed ^ 0x7265736375653131ull};
}

const Crash* Simulation::crashing(Id vehicle) const {
    const auto& all = w.emergency.crashes;
    for (auto c = all.rbegin(); c != all.rend() && w.now - c->t <= static_cast<SimTime>(kCrashSeconds) + 1; ++c)
        if (!c->settled && static_cast<double>(w.now - c->t) < c->seconds)
            for (const auto& p : c->parties)
                if (p.vehicle == vehicle) return &*c;
    return nullptr;
}

void Simulation::collide(Incident& inc, Id mover) {
    const Id incident = inc.id, edge = at(w.movers, mover).on;
    const Edge& e = at(w.edges, edge);
    Rng& r = w.emergency.rng;
    const double severity = inc.severity;
    const auto actor = [&](Id id) {
        const Mover& m = at(w.movers, id);
        Crasher a;
        a.mover = id, a.vehicle = m.vehicle;
        if (m.kind == MoverKind::Civilian) a.civilian = m.owner;
        a.back = e.from != m.node;
        if (m.stage != Stage::Network) { // on the way out of a space or into one: from the direction they face
            double x, y, h;
            moverPosition(m, x, y, h);
            const RoadSpot s = streetSpot(edge, e.length / 2, 0, false);
            a.back = std::cos(h - s.heading) < 0;
        }
        a.spec = vehicleSpec(at(w.vehicles, m.vehicle).kind);
        double h;
        moverPosition(m, a.body.x, a.body.y, h);
        a.body.heading = h;
        a.before = m.trafficMotion.empty() ? 6 : trafficSpeed(m.trafficMotion, static_cast<double>(w.now));
        return a;
    };
    const auto along = [&](const Crasher& a) {
        if (!e.points.empty()) return roadFoot(w, e, a.body.x, a.body.y).along;
        const Node &p = at(w.nodes, e.from), &q = at(w.nodes, e.to);
        return ((a.body.x - p.x) * (q.x - p.x) + (a.body.y - p.y) * (q.y - p.y)) / e.length;
    };
    Crasher one = actor(mover), two;
    // Whoever comes next: the car in front, the one behind, or one from the other side.
    CrashKind kind = CrashKind::Alone;
    double nearest = 140;
    const double place = along(one);
    for (Id id = 0; id < sizeOf(w.movers); ++id) {
        const Mover& m = at(w.movers, id);
        if (id == mover || !m.active || m.mode != TravelMode::Drive || m.on != edge ||
            (m.kind != MoverKind::Civilian && m.kind != MoverKind::Bus && m.kind != MoverKind::Delivery) || m.vehicle == kNone ||
            at(w.vehicles, m.vehicle).status != VehicleStatus::Available)
            continue;
        Crasher o = actor(id);
        const double apart = (along(o) - place) * (one.back ? -1 : 1);
        if (o.back != one.back ? apart < 12 : std::abs(apart) < 5) continue;
        if (std::abs(apart) >= nearest) continue;
        nearest = std::abs(apart);
        kind = o.back != one.back ? CrashKind::Opposing : CrashKind::RearEnd;
        two = o;
        if (kind == CrashKind::RearEnd && apart < 0) std::swap(one, two), nearest = -apart;
    }
    if (kind == CrashKind::RearEnd)
        for (const auto* p : {&one, &two})
            if (at(w.movers, p->mover).stage != Stage::Network) nearest = std::min(nearest, 30.0);
    // Two who arrive at the same junction from different streets: one of them did not look.
    double reach = 0; // metres from the first to where their ways cross
    if (kind == CrashKind::Alone) {
        const double ux = std::cos(one.body.heading), uy = std::sin(one.body.heading);
        for (Id id = 0; id < sizeOf(w.movers); ++id) {
            const Mover& m = at(w.movers, id);
            if (id == mover || !m.active || m.mode != TravelMode::Drive || m.on == edge || m.vehicle == kNone ||
                m.stage != Stage::Network ||
                (m.kind != MoverKind::Civilian && m.kind != MoverKind::Bus && m.kind != MoverKind::Delivery) ||
                at(w.vehicles, m.vehicle).status != VehicleStatus::Available || isVessel(at(w.vehicles, m.vehicle).kind))
                continue;
            Crasher o = actor(id);
            const double vx = std::cos(o.body.heading), vy = std::sin(o.body.heading), cross = ux * vy - uy * vx;
            if (std::abs(cross) < 0.5) continue;
            const double dx = o.body.x - one.body.x, dy = o.body.y - one.body.y;
            const double mine = (dx * vy - dy * vx) / cross, theirs = (dx * uy - dy * ux) / cross;
            if (mine < 12 || theirs < 12 || mine > 75 || theirs > 75 || mine + theirs > nearest) continue;
            nearest = mine + theirs, reach = mine;
            kind = CrashKind::Crossing;
            two = o;
            two.wait = theirs;
        }
    }
    double lateral = 0; // of a parked car, to the right of the lane
    if (kind == CrashKind::Alone) {
        const double sx = std::cos(one.body.heading), sy = std::sin(one.body.heading);
        for (const auto& v : w.vehicles) {
            if (v.place.kind != PlaceKind::Space || v.mover != kNone || v.owner == kNone || v.status != VehicleStatus::Available)
                continue;
            const Space& k = at(parking_->spaces, v.place.id);
            if (k.level != 0 || k.edge != edge) continue;
            const double dx = k.x - one.body.x, dy = k.y - one.body.y, ahead = dx * sx + dy * sy, right = dy * sx - dx * sy;
            if (ahead < 15 || ahead > std::min(nearest, 90.0) || std::abs(right) < 0.5 || std::abs(right) > 7) continue;
            nearest = ahead, lateral = right;
            kind = CrashKind::Parked;
            two = Crasher{};
            two.vehicle = v.id;
            two.spec = vehicleSpec(v.kind);
            two.body.x = k.x, two.body.y = k.y, two.body.heading = k.heading;
        }
    }

    const double limit = e.speed * 1.1;
    const double target = 3 + 15 * severity; // closing speed that the driver is still doing when it happens
    one.before =
        std::clamp(std::max(one.before, std::min(limit, target * (kind == CrashKind::Opposing ? 0.6 : 1.1))), 4.0, limit);
    if (kind == CrashKind::RearEnd) two.before = std::max(0.0, std::min(two.before, one.before - target * 0.8));
    if (kind == CrashKind::Opposing) two.before = std::clamp(two.before, 3.0, limit * 0.8);
    if (kind == CrashKind::Crossing) { // both keep their speed and arrive together
        one.before = std::min(one.before, reach / 1.2);
        const double t = std::max(reach / one.before, two.wait / limit);
        one.before = reach / t, two.before = two.wait / t;
    }
    const auto start = [](Crasher& a) {
        a.body.vx = a.before * std::cos(a.body.heading), a.body.vy = a.before * std::sin(a.body.heading);
    };
    start(one);
    if (kind != CrashKind::Alone) start(two);

    // The road is taken as straight here: these are its last hundred metres before the impact.
    const double hers = two.body.heading, xb = two.body.x, yb = two.body.y;
    const double hx = std::cos(one.body.heading), hy = std::sin(one.body.heading), x0 = one.body.x, y0 = one.body.y;
    const double facing = one.body.heading;
    double wrong = 0; // where the first driver drifts to, to the right of the lane
    if (kind == CrashKind::Opposing) wrong = (two.body.y - y0) * hx - (two.body.x - x0) * hy;
    if (kind == CrashKind::Parked) wrong = lateral - (lateral > 0 ? 1 : -1) * r.range(0.3, 0.9);
    if (kind == CrashKind::RearEnd) wrong = r.range(-0.5, 0.5);
    if (kind == CrashKind::Alone) wrong = r.range(2.0, 3.4);
    const double grip = surface();
    const auto steer = [&](const Crasher& a, double goal, double heading, double ox, double oy) {
        const double c = std::cos(heading), s = std::sin(heading);
        const double off = (a.body.y - oy) * c - (a.body.x - ox) * s; // to the right of the lane
        const double lean = halfTurn(a.body.heading - heading), v = std::max(3.0, a.body.speed());
        const double wish = std::clamp((goal - off) * 0.9 / v, -0.35, 0.35);
        return std::clamp((wish - lean) * 1.6 / v * a.spec.turn, -1.0, 1.0);
    };
    double t = 0, hit = -1, closing = 0;
    const auto record = [&](Crasher& a) {
        for (double v : {a.body.x, a.body.y, a.body.heading, a.body.roll, a.body.pitch}) a.track.push_back(settledValue(v));
    };
    for (int n = 0; t < kCrashSeconds; ++n, t = n * kCrashStep) {
        if (n % 5 == 0) {
            record(one);
            if (kind != CrashKind::Alone) record(two);
        }
        const bool struck = hit >= 0;
        if ((struck || kind == CrashKind::Alone) && one.body.speed() < 0.05 &&
            (kind == CrashKind::Alone || two.body.speed() < 0.05))
            break;
        physics::VehicleControls a, b;
        if (struck) {
            a.brake = 0.8, b.brake = kind == CrashKind::Parked ? 0.6 : 0.8;
        } else {
            a.steer = steer(one, wrong, facing, x0, y0);
            a.throttle = one.body.speed() < one.before ? 0.4 : 0;
            if (kind == CrashKind::Alone) { // off the lane, then hard on the brakes
                a.brake = t > 1.2 ? 1 : 0;
                if (t > 1.2 && one.body.speed() < one.before * 0.75) hit = t;
            } else {
                const double dx = two.body.x - one.body.x, dy = two.body.y - one.body.y;
                const double gap = std::sqrt(dx * dx + dy * dy) - (one.spec.length + two.spec.length) / 2;
                const double meeting = std::abs((one.body.vx - two.body.vx) * hx + (one.body.vy - two.body.vy) * hy);
                // Too late, by as much as makes the blow what it is.
                if (kind != CrashKind::Crossing && meeting > target &&
                    gap < (meeting * meeting - target * target) / (2 * one.spec.emergency * grip))
                    a.brake = 1;
                if (kind == CrashKind::Opposing) {
                    b.steer = steer(two, -wrong, facing + 3.14159265358979, x0, y0);
                    if (gap < 18) b.brake = 0.7;
                } else if (kind == CrashKind::RearEnd) {
                    b.steer = steer(two, 0, facing, x0, y0);
                    if (gap < nearest * 0.7) b.brake = 0.5;
                }
                if (kind == CrashKind::Crossing) {
                    b.steer = steer(two, 0, hers, xb, yb);
                    b.throttle = two.body.speed() < two.before ? 0.4 : 0;
                    if (gap < 7) b.brake = 0.8;
                }
                if (kind == CrashKind::Parked) b.brake = 1;
            }
        }
        physics::stepVehicle(one.spec, one.body, a, grip, kCrashStep);
        if (kind == CrashKind::Alone) continue;
        physics::stepVehicle(two.spec, two.body, b, grip, kCrashStep);
        const physics::Impact c = physics::collideVehicles(one.spec, one.body, two.spec, two.body);
        if (!c.hit) continue;
        if (hit < 0) hit = t;
        if (c.closing > closing) {
            closing = c.closing;
            one.side = physics::sideOf(one.spec, one.body, c.x, c.y);
            two.side = physics::sideOf(two.spec, two.body, c.x, c.y);
        }
        one.change = std::max(one.change, c.changeA), two.change = std::max(two.change, c.changeB);
        one.struck = std::max(one.struck, c.closing), two.struck = std::max(two.struck, c.closing);
    }
    const bool touched = kind != CrashKind::Alone && closing > 0;
    if (!touched) { // the kerb and what stands on it stop the car
        one.struck = std::max(2.6, one.before * (0.25 + 0.5 * severity));
        one.change = one.struck * 0.8;
        one.side = r.chance(0.5) ? 0 : 1;
    }

    Crash crash;
    crash.incident = incident;
    crash.edge = edge;
    crash.kind = kind;
    crash.t = w.now;
    crash.seconds = settledValue(t);
    crash.closing = settledValue(closing);
    const auto involve = [&](Crasher& a, bool damaged) {
        CrashParty p;
        p.vehicle = a.vehicle;
        p.civilian = a.civilian;
        p.speed = settledValue(a.before), p.change = settledValue(a.change), p.side = a.side;
        p.track = std::move(a.track);
        const Id node = at(w.nodes, e.from).edges.empty() ? e.to
                        : std::hypot(a.body.x - at(w.nodes, e.from).x, a.body.y - at(w.nodes, e.from).y) <
                                std::hypot(a.body.x - at(w.nodes, e.to).x, a.body.y - at(w.nodes, e.to).y)
                            ? e.from
                            : e.to;
        if (a.civilian != kNone) {
            Civilian& c = at(w.civilians, a.civilian);
            abandonJourney(c.body);
            c.mover = kNone;
            ++c.chain;
            civilianLeave(c);
        }
        if (a.civilian == kNone && a.mover != kNone) { // a bus or a van: the round goes on when it is mended
            const MoverKind service = at(w.movers, a.mover).kind;
            const Id round = at(w.movers, a.mover).owner;
            haltVehicle(a.vehicle);
            at(service == MoverKind::Bus ? w.buses : w.vans, round).mover = kNone;
            schedule(w.now + 10 * kMinute, EventType::ServiceNext, round, static_cast<Id>(service));
        }
        putVehicle(at(w.vehicles, a.vehicle), {PlaceKind::Point, node, settledValue(a.body.x), settledValue(a.body.y),
                                               settledValue(halfTurn(a.body.heading))});
        if (damaged) {
            const auto& body = w.scenario.damageModel.materials.of[idx(physics::Material::Bodywork)];
            const double loss = std::max(0.05, physics::severity(body.toughness, a.struck));
            addDamage(TargetKind::Vehicle, a.vehicle, loss, incident, DamageCause::Impact, a.side);
            if (Vehicle& v = at(w.vehicles, a.vehicle); v.status < VehicleStatus::AwaitingRepair)
                v.status = VehicleStatus::AwaitingRepair; // nobody drives on from a crash before somebody has looked at it
        }
        if (a.civilian != kNone) {
            // What the belt and the bodywork leave of it. Abstract: it only sets how long somebody needs care.
            const double risk = clamp01((a.change - 1.2) / 9);
            if (r.chance(0.15 + 0.8 * risk)) {
                const double spread = r.range(0.7, 1.2);
                if (risk > 0.05) p.harm = clamp01((0.12 + 0.75 * risk) * spread);
            }
            Civilian& c = at(w.civilians, a.civilian);
            c.body.at = {PlaceKind::Vehicle, a.vehicle};
            c.node = node;
            c.state = c.destinationState = CivilianState::Errand;
            c.destination = kNone;
            if (w.society.enabled) soul(c.id).errand = Errand::Report, soul(c.id).task = incident;
            w.regional.collisions.push_back({incident, a.vehicle, a.civilian, 0, p.harm > 0, false});
        }
        crash.parties.push_back(std::move(p));
    };
    const Id reached = one.vehicle;
    involve(one, true);
    if (touched) involve(two, true);
    ++w.emergency.stats.crashes;
    w.emergency.stats.twoVehicle += touched;
    const SimTime over = w.now + static_cast<SimTime>(std::ceil(t)) + 1;
    w.emergency.crashes.push_back(std::move(crash));
    Incident& stored = at(w.incidents, incident);
    const Place where = at(w.vehicles, reached).place;
    if (w.society.enabled && !spotOf(incident)) w.society.spots.push_back({incident, where});
    stored.node = where.id;
    schedule(over, EventType::CrashSettled, incident);
}

/// Everything stands. Whoever can gets out; the others wait inside for help.
void Simulation::crashSettled(Id incident) {
    auto& all = w.emergency.crashes;
    const auto found = std::find_if(all.begin(), all.end(), [&](const Crash& c) { return c.incident == incident && !c.settled; });
    if (found == all.end()) return;
    found->settled = true;
    std::vector<CrashParty> parties;
    for (auto& p : found->parties) p.track.clear(), p.track.shrink_to_fit(), parties.push_back(p);
    for (const auto& p : parties) {
        if (!w.society.enabled || at(w.incidents, incident).closed) strand(p.vehicle); // else after the examination
        if (p.civilian == kNone) continue;
        Civilian& c = at(w.civilians, p.civilian);
        if (!c.body.at.is(PlaceKind::Vehicle, p.vehicle)) continue;
        const Place car = at(w.vehicles, p.vehicle).place;
        if (!w.society.enabled) {
            c.body.at = car.kind == PlaceKind::Point ? car : Place{PlaceKind::Node, c.node};
            if (p.harm > 0) {
                c.state = CivilianState::AwaitingCare;
                c.body.health = std::max(0.15, 1 - p.harm);
                ++c.injuries;
                ++at(w.incidents, incident).casualties;
                ++w.today.casualties;
            } else {
                civilianTravel(c, c.home, CivilianState::Home);
            }
            continue;
        }
        if (p.harm > 0) {
            const Id hurt = newPatient(p.civilian, p.harm, incident);
            Rng& r = w.emergency.rng;
            const double u = r.uniform();
            if (car.kind == PlaceKind::Point && u < 1.6 * (p.harm - 0.25))
                trap(hurt, incident, TrapKind::Vehicle, p.vehicle, kNone, r.range(500, 1500));
        } else if (car.kind == PlaceKind::Point && at(w.incidents, incident).status != IncidentStatus::Resolved) {
            Place beside = car; // the driver waits beside the car for the police
            beside.x -= 2.6 * std::sin(car.heading), beside.y += 2.6 * std::cos(car.heading);
            stepOut(c, beside);
            soul(c.id).errand = Errand::Report, soul(c.id).task = incident;
            ++w.society.stats.callers;
        } else {
            c.body.at = car;
            goHome(c.id);
        }
    }
}

} // namespace metro
