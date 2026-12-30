// SPDX-License-Identifier: Apache-2.0
// Seats and doors. Everybody in a vehicle has a seat of their own and gets in and out through the door beside it, one after the
// other. Also what happens when a vehicle gives up on the road.
#include "Institutions/Fleet.h"
#include "Transportation/LaneMotion.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr SimTime kThroughDoor = 3;   ///< seconds from the seat to beside the vehicle
constexpr SimTime kBoardingKept = 20; ///< seconds for which a camera may still ask
constexpr double kBreakdown = 4e-8;   ///< for every metre with a vehicle in good order
} // namespace

void Simulation::stepAside(const Vehicle& v) {
    if (w.society.beats.empty()) return;
    double x, y, h;
    placePosition(v.place, x, y, h);
    const double length = vehicleLength(v.kind) / 2 + 0.3, width = vehicleWidth(v.kind) / 2 + 0.3;
    for (auto& b : w.society.beats) {
        if (b.chore == Chore::Return) continue;
        const double dx = b.goal.x - x, dy = b.goal.y - y;
        const double along = dx * std::cos(h) + dy * std::sin(h), across = dy * std::cos(h) - dx * std::sin(h);
        if (std::abs(along) > length || std::abs(across) > width) continue;
        const double more = (across < 0 ? -1 : 1) * (width + 0.4) - across;
        b.goal.x -= more * std::sin(h), b.goal.y += more * std::cos(h);
        b.there = false;
    }
}

/// Crews sit in the order of their crew, the driver first; whoever they take along sits behind them.
int Simulation::seatOf(Id vehicle, int64_t who) const {
    const Vehicle& v = at(w.vehicles, vehicle);
    int seat = 0;
    if (v.unit != kNone) {
        const auto& crew = at(w.units, v.unit).crew;
        if (who % 4 == 2)
            if (const auto k = std::find(crew.begin(), crew.end(), static_cast<Id>(who / 4)); k != crew.end())
                return static_cast<int>(k - crew.begin());
        seat = std::max(crewSize(v.kind), sizeOf(crew));
    }
    for (const auto& c : w.civilians) {
        if (!c.body.at.is(PlaceKind::Vehicle, vehicle)) continue;
        if (who == 4 * int64_t{c.id} + 1) return seat;
        ++seat;
    }
    for (const auto& p : w.people) {
        if (!p.body.at.is(PlaceKind::Vehicle, vehicle) || (p.unit != kNone && p.unit == v.unit)) continue;
        if (who == 4 * int64_t{p.id} + 2) return seat;
        ++seat;
    }
    return seat;
}

void Simulation::throughDoor(int64_t who, Id vehicle, int seat, bool out, SimTime delay) {
    auto& all = w.emergency.boardings;
    all.erase(
        std::remove_if(all.begin(), all.end(), [&](const Boarding& b) { return b.who == who || b.to + kBoardingKept < w.now; }),
        all.end());
    SimTime from = w.now + delay;
    const int door = seat < 4 ? seat % 2 + 2 * (seat / 2) : 4 + seat % 2; // the seats behind share the rear doors
    for (const auto& b : all)
        if (b.vehicle == vehicle && b.to > from && (b.seat < 4 ? b.seat % 2 + 2 * (b.seat / 2) : 4 + b.seat % 2) == door)
            from = b.to;
    all.push_back({who, vehicle, seat, out, from, from + kThroughDoor});
    ++w.emergency.stats.boardings;
}

/// When somebody who is getting out can begin to do something else.
SimTime Simulation::outOfDoor(int64_t who) const {
    for (const auto& b : w.emergency.boardings)
        if (b.who == who && b.out) return b.to;
    return w.now;
}

/// Whether a vehicle gives up on this stretch, and where.
void Simulation::mayBreakDown(Id mover, double metres) {
    const Mover& m = at(w.movers, mover);
    if (!w.society.enabled || m.vehicle == kNone || m.kind == MoverKind::Works) return;
    const Vehicle& v = at(w.vehicles, m.vehicle);
    if (isVessel(v.kind)) return;
    const double wear = 1 - v.condition;
    Rng& r = w.emergency.rng;
    const double u = r.uniform();
    if (u > metres * kBreakdown * (1 + 25 * wear * wear)) return;
    const double part = r.range(0.25, 0.75);
    const SimTime span = std::max<SimTime>(1, m.leaves - w.now);
    schedule(w.now + 1 + static_cast<SimTime>(part * static_cast<double>(span)), EventType::Breakdown, mover, m.generation);
}

void Simulation::breakdown(Id mover, int generation) {
    const Mover m = at(w.movers, mover);
    if (!m.active || m.generation != generation || m.vehicle == kNone || m.stage != Stage::Network) return;
    const Id vehicle = m.vehicle;
    ++w.emergency.stats.breakdowns;
    Id driver = kNone, unit = kNone;
    if (m.kind == MoverKind::Civilian) {
        Civilian& c = at(w.civilians, m.owner);
        driver = c.id;
        abandonJourney(c.body);
        c.mover = kNone;
        ++c.chain;
        civilianLeave(c);
    } else if (m.kind == MoverKind::Unit) {
        unit = m.owner;
    } else if (m.kind == MoverKind::Officer) {
        abandonJourney(at(w.people, m.owner).body);
    }
    haltVehicle(vehicle);
    if (m.kind == MoverKind::Bus || m.kind == MoverKind::Delivery) {
        at(m.kind == MoverKind::Bus ? w.buses : w.vans, m.owner).mover = kNone;
        schedule(w.now + 30 * kMinute, EventType::ServiceNext, m.owner, static_cast<Id>(m.kind));
    }
    addDamage(TargetKind::Vehicle, vehicle, 0.16, kNone, DamageCause::Failure);
    const Place here = at(w.vehicles, vehicle).place;
    log(LogCategory::Recovery, 0,
        at(w.vehicles, vehicle).callsign + " has broken down on " + (m.on != kNone ? at(w.edges, m.on).name : "the road") + ".",
        at(w.vehicles, vehicle).agency);
    if (unit != kNone) { // the call goes back to the dispatcher
        const Id incident = at(w.units, unit).incident;
        if (incident != kNone) {
            auto& units = at(w.incidents, incident).units;
            units.erase(std::remove(units.begin(), units.end(), unit), units.end());
        }
        at(w.units, unit).mover = kNone;
        standDown(unit);
        const auto status = incident == kNone ? IncidentStatus::Resolved : at(w.incidents, incident).status;
        if (status == IncidentStatus::Reported || status == IncidentStatus::OnScene) dispatch(at(w.incidents, incident));
        return;
    }
    strand(vehicle);
    if (driver != kNone) {
        Civilian& c = at(w.civilians, driver);
        Place beside = here;
        beside.x -= 1.5 * std::sin(here.heading), beside.y += 1.5 * std::cos(here.heading);
        throughDoor(4 * int64_t{driver} + 1, vehicle, 0, true, 2);
        stepOut(c, beside.kind == PlaceKind::Point ? beside : Place{PlaceKind::Node, nodeOf(here)});
        goHome(driver);
    } else if (m.kind == MoverKind::Officer) {
        at(w.people, m.owner).body.at = here.kind == PlaceKind::Point ? here : Place{PlaceKind::Node, nodeOf(here)};
        officerMoves(m.owner);
    }
}

} // namespace metro
