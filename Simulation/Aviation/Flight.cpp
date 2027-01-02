// SPDX-License-Identifier: Apache-2.0
// Helicopters. They belong to an agency like its cars, their crews come from its air support division, and dispatchers, shifts,
// damage, the workshop and the budget treat them like every other vehicle. What is different is the way from one place to
// another: a rotor has to run up, the machine climbs clear of the roofs, flies there as a rigid body under that rotor and needs a
// place to land. Events a second apart carry a flight, and only while somebody flies. See Documentation/AVIATION.md.
#include "Establishment/Establishment.h"
#include "Institutions/Fleet.h"
#include "Physics/Angle.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr int kSubsteps = 10;      ///< of the flight model in a second
constexpr double kStoreyUp = 3.5;  ///< metres
constexpr double kRoof = 5;        ///< gables, chimneys and masts
constexpr double kTrees = 22;      ///< nothing between the houses is higher
constexpr double kAbove = 30;      ///< kept free below a helicopter on its way
constexpr double kLowest = 110;    ///< of the travel over the ground
constexpr double kCircle = 120;    ///< radius in which a crew circles
constexpr double kCircling = 20;   ///< m/s
constexpr double kNearScene = 230; ///< a crew on foot does not go further with a stretcher
constexpr double kNearBase = 320;
constexpr double kWorthFlying = 900; ///< metres to the hospital; less is quicker by road
constexpr double kSevere = 0.5;      ///< harm from which a patient goes by air
constexpr double kLitre = 1.9;       ///< price of a kilogramme of fuel
constexpr double kPadCost = 900000;  ///< tank, lights and workshop
constexpr double kHoursBetweenServices = 25;
constexpr SimTime kBroughtBack = 5 * kHour; ///< by road, when nobody can fly it home

double apart(double ax, double ay, double bx, double by) {
    const double dx = bx - ax, dy = by - ay;
    return std::sqrt(dx * dx + dy * dy);
}
/// Direction of something, without the last digits, in which compilers differ.
double bearing(double dx, double dy) { return std::round(std::atan2(dy, dx) * 1e6) / 1e6; }
bool searching(FlightTask t) { return t == FlightTask::Patrol || t == FlightTask::Overwatch || t == FlightTask::Search; }
} // namespace

// --- The machine and the air ------------------------------------------------------------------------------------------------

const Aircraft* Simulation::aircraftOf(Id vehicle) const {
    for (const auto& a : w.aviation.fleet)
        if (a.vehicle == vehicle) return &a;
    return nullptr;
}
Aircraft* Simulation::aircraftOf(Id vehicle) { return const_cast<Aircraft*>(std::as_const(*this).aircraftOf(vehicle)); }

bool Simulation::aloft(Id vehicle) const {
    const Aircraft* a = w.aviation.enabled ? aircraftOf(vehicle) : nullptr;
    return a && a->phase != FlightPhase::Parked;
}

bool Simulation::flyable() const { return w.weather != Weather::Storm && w.weather != Weather::Snow; }

/// The wind turns from day to day and comes in gusts. It follows from the time alone, so that a replay meets the same one.
physics::Wind Simulation::windNow() const {
    static constexpr double mean[] = {3, 7, 17, 11, 2};
    const double t = static_cast<double>(w.now);
    const double way = 2.4 * static_cast<double>(w.now / kDay % 97) + 0.5 * physics::headingOf(t / 9000).sin;
    const double force = mean[idx(w.weather)] * (1 + 0.25 * physics::headingOf(t / 7.3).sin * physics::headingOf(t / 31.7).sin);
    const physics::Heading h = physics::headingOf(way);
    return {force * h.cos, force * h.sin};
}

/// Height that clears everything within `half` metres of a line.
double Simulation::clearOver(double ax, double ay, double bx, double by, double half) const {
    const double length = apart(ax, ay, bx, by), ux = length > 0 ? (bx - ax) / length : 1,
                 uy = length > 0 ? (by - ay) / length : 0;
    const auto near = [&](double x, double y, double reach) {
        const double along = std::clamp((x - ax) * ux + (y - ay) * uy, 0.0, length);
        return apart(x, y, ax + ux * along, ay + uy * along) < reach;
    };
    double top = -1e9;
    for (const auto& n : w.nodes)
        if (near(n.x, n.y, half + 150)) top = std::max(top, n.z + kTrees);
    for (const auto& b : w.buildings)
        if (near(b.x, b.y, half + std::max(b.width, b.depth) / 2)) top = std::max(top, b.z + b.floors * kStoreyUp + kRoof);
    return (top < -1e8 ? 0 : top) + kAbove;
}

// --- Places to land ---------------------------------------------------------------------------------------------------------

/// A map brings its own list. Where there is none, the open ground beside the junctions is looked at.
void Simulation::findSites() {
    auto& sites = w.aviation.sites;
    if (!sites.empty()) return;
    sites = landing;
    if (!sites.empty()) return;
    constexpr double kNeeds = 11;
    for (const auto& n : w.nodes)
        for (const double dy : {-70.0, -35.0, 35.0, 70.0})
            for (const double dx : {-70.0, -35.0, 35.0, 70.0}) {
                const double x = n.x + dx, y = n.y + dy;
                double free = 40;
                for (const auto& b : w.buildings)
                    if (const double d = apart(x, y, b.x, b.y) - std::max(b.width, b.depth) * 0.71; d < free) free = d;
                if (free < kNeeds) continue;
                for (const auto& e : w.edges) {
                    if (e.kind == RoadKind::Water) continue;
                    free = std::min(free, roadFoot(w, e, x, y).away - roadWidth(e) / 2);
                }
                if (free < kNeeds) continue;
                for (const auto& s : parking_->spaces) free = std::min(free, apart(x, y, s.x, s.y) - 3);
                if (free < kNeeds) continue;
                if (std::none_of(sites.begin(), sites.end(), [&](const LandingSite& s) { return apart(s.x, s.y, x, y) < 25; }))
                    sites.push_back({x, y, n.z, free});
            }
}

/// Free for a helicopter: no other one stands there or is on its way, and no vehicle has been left on it.
bool Simulation::siteFree(Id site, Id vehicle) const {
    const LandingSite& s = at(w.aviation.sites, site);
    for (const auto& a : w.aviation.fleet)
        if (a.vehicle != vehicle) {
            for (const Id other : {a.site, a.pad})
                if (other != kNone && apart(at(w.aviation.sites, other).x, at(w.aviation.sites, other).y, s.x, s.y) < 24)
                    return false;
        }
    return std::none_of(standing_.begin(), standing_.end(), [&](Id v) {
        const Place& p = at(w.vehicles, v).place;
        return v != vehicle && apart(p.x, p.y, s.x, s.y) < 7 + vehicleLength(at(w.vehicles, v).kind) / 2;
    });
}

Id Simulation::siteNear(double x, double y, double reach, Id vehicle) const {
    Id best = kNone;
    for (Id i = 0; i < sizeOf(w.aviation.sites); ++i) {
        const LandingSite& s = at(w.aviation.sites, i);
        const double d = apart(s.x, s.y, x, y);
        if (d < reach && siteFree(i, vehicle)) reach = d, best = i;
    }
    return best;
}

/// A new helicopter stands on its pad, the best place beside the station.
void Simulation::baseAircraft(Vehicle& v) {
    auto& air = w.aviation;
    if (!air.enabled) air.enabled = true, air.rng = Rng{w.seed ^ 0x6865656c69636f70ull};
    findSites();
    Aircraft a;
    a.vehicle = v.id;
    v.bay = kNone;
    const Agency& ag = at(w.agencies, v.agency);
    double least = 1e18;
    for (Id f : ag.facilities) { // the station with the nearest free ground
        const Building& b = at(w.buildings, f);
        const Id site = siteNear(b.x, b.y, 1e9, v.id);
        if (site == kNone) continue;
        if (const double d = apart(b.x, b.y, at(air.sites, site).x, at(air.sites, site).y); d < least)
            least = d, a.pad = site, v.home = f;
    }
    if (a.pad == kNone) return;
    const LandingSite& s = at(air.sites, a.pad);
    a.site = a.pad;
    a.body.x = s.x, a.body.y = s.y, a.body.z = a.floor = s.z;
    a.fuel = rotorSpec(v.kind).capacity;
    air.fleet.push_back(a);
    putVehicle(v, {PlaceKind::Point, nodeNear(s.x, s.y), s.x, s.y, 0});
}

Id Simulation::nodeNear(double x, double y) const {
    Id best = 0;
    double least = 1e18;
    for (Id n = 0; n < sizeOf(w.nodes); ++n)
        if (const double d = apart(at(w.nodes, n).x, at(w.nodes, n).y, x, y); d < least && !at(w.nodes, n).edges.empty())
            least = d, best = n;
    return best;
}

// --- The service ------------------------------------------------------------------------------------------------------------

VehicleKind Simulation::helicopterFor(const Agency& ag) const {
    return ag.can[idx(Capability::Medical)]  ? VehicleKind::RescueHelicopter
           : ag.can[idx(Capability::Patrol)] ? VehicleKind::PoliceHelicopter
                                             : VehicleKind::Count;
}

/// The minister pays for an air service. `ready`: the city has had it all along; otherwise people are trained and a machine is
/// ordered first.
std::string Simulation::establishAir(Id agency, bool ready) {
    if (ready) advanceTo(w.now); // the first shift of a new city begins without it, in a replay as well
    Agency& ag = at(w.agencies, agency);
    const VehicleKind kind = helicopterFor(ag);
    if (kind == VehicleKind::Count) return "the " + ag.shortName + " has no task for a helicopter";
    if (ready && w.now > 0) return "a helicopter has to be ordered; only a new city can begin with one";
    est::Establishment staff(*this);
    if (staff.owns(ag, static_cast<int>(kind))) return "the " + ag.shortName + " has a helicopter";
    for (const auto& e : w.events)
        if (e.type == EventType::VehicleDelivery && e.a == agency && e.b == static_cast<Id>(kind))
            return "the " + ag.shortName + " is waiting for its helicopter";
    auto& air = w.aviation;
    const bool before = air.enabled;
    findSites();
    if (!std::any_of(ag.facilities.begin(), ag.facilities.end(),
                     [&](Id f) { return siteNear(at(w.buildings, f).x, at(w.buildings, f).y, kNearBase, kNone) != kNone; })) {
        if (!before) air.sites.clear();
        return "there is no open ground near any station of the " + ag.shortName;
    }
    const double cost = vehiclePrice(kind) + kPadCost;
    if (!ready && ag.balance < cost) {
        if (!before) air.sites.clear();
        return "a helicopter with its base costs " + std::to_string(static_cast<int64_t>(cost)) + ", and the " + ag.shortName +
               " has " + std::to_string(static_cast<int64_t>(ag.balance));
    }
    if (!before) air.enabled = true, air.rng = Rng{w.seed ^ 0x6865656c69636f70ull};
    staff.foundAirSupport(ag, ready);
    if (ready) {
        createVehicle(ag, kind);
    } else {
        ag.balance -= cost, ag.spentFleet += cost;
        schedule(w.now + 90 * kDay, EventType::VehicleDelivery, agency, static_cast<Id>(kind));
    }
    staff.shareVehicles(ag);
    log(LogCategory::Director, 1,
        ready ? "The " + ag.shortName + " keeps a helicopter at " +
                    at(w.buildings, at(w.vehicles, ag.vehicles.back()).home).name + "."
              : "The minister funds an air service of the " + ag.shortName + "; the helicopter comes in three months.",
        agency);
    return {};
}

/// Petrol, hours and money after a flight.
void Simulation::turnround(Aircraft& a) {
    const Vehicle& v = at(w.vehicles, a.vehicle);
    const double missing = rotorSpec(v.kind).capacity - a.fuel;
    if (missing < 1) return;
    a.fuel += missing;
    a.ready = w.now + 2 * kMinute + static_cast<SimTime>(missing / 1.3);
    Agency& ag = at(w.agencies, v.agency);
    ag.balance -= missing * kLitre, ag.spentFleet += missing * kLitre;
    w.aviation.stats.fuel += missing, w.aviation.stats.cost += missing * kLitre;
}

bool Simulation::aircraftDue(const Vehicle& v) const {
    const Aircraft* a = aircraftOf(v.id);
    return a && a->hours - a->servicedAt >= kHoursBetweenServices;
}

/// What it takes to get back to the pad from a place, with something to spare.
double Simulation::fuelHome(const Aircraft& a, double x, double y) const {
    const physics::RotorSpec s = rotorSpec(at(w.vehicles, a.vehicle).kind);
    const LandingSite& pad = at(w.aviation.sites, a.pad);
    return s.burn * 1.25 * (apart(x, y, pad.x, pad.y) / (0.8 * s.cruise) + 240) + 0.1 * s.capacity;
}

/// Whether this crew could take a call now.
bool Simulation::airReady(const Unit& u, const Aircraft& a) const {
    const Vehicle& v = at(w.vehicles, a.vehicle);
    if (u.crew.empty() || u.incident != kNone || u.ending || v.status != VehicleStatus::InUse || engaged(u.id)) return false;
    if (u.shiftEnds - w.now < 20 * kMinute) return false;
    if (a.phase == FlightPhase::Parked)
        return u.status == UnitStatus::Station && a.site == a.pad && w.now >= a.ready && crewTogether(u);
    return a.task == FlightTask::Patrol || a.task == FlightTask::Return;
}

// --- Calls ------------------------------------------------------------------------------------------------------------------

/// Somebody badly hurt far from a hospital is fetched by air; what is better seen from above is watched. Ground crews are sent in
/// any case: this comes on top of them, and nothing of it is asked where the city has no helicopter.
void Simulation::askAir(Incident& inc) {
    auto& air = w.aviation;
    if (!air.enabled || !w.society.enabled || inc.status == IncidentStatus::Undetected) return;
    Place spot{PlaceKind::Point, inc.node, at(w.nodes, inc.node).x, at(w.nodes, inc.node).y, 0};
    if (const Place* p = spotOf(inc.id)) spot = *p;
    double worst = 0;
    for (const auto& p : w.society.patients)
        if (p.incident == inc.id && p.stage != CareStage::Over && p.stage != CareStage::Riding && p.harm > worst)
            worst = p.harm, placePosition(whereLies(p), spot.x, spot.y, spot.heading);
    const std::string& key = at(w.scenario.incidentTypes, inc.reportedType).key;
    const SearchEffort* search = searchFor(inc.id);
    const bool looks = search && search->stage == SearchStage::Active && !search->sectors.empty();
    const bool watch = looks || ((key == "armed_incident" || key == "civil_disturbance" || key == "violent_crime") &&
                                 inc.reportedSeverity > 0.45);
    bool rescue = worst >= kSevere;
    if (rescue) {
        const Id hospital = nearestHospital(inc.node);
        rescue =
            hospital != kNone && apart(at(w.buildings, hospital).x, at(w.buildings, hospital).y, spot.x, spot.y) > kWorthFlying;
    }
    if (!rescue && !watch) return;
    const auto refuse = [&](int& count) {
        if (std::count(air.refused.begin(), air.refused.end(), inc.id)) return;
        air.refused.push_back(inc.id);
        if (air.refused.size() > 40) air.refused.erase(air.refused.begin());
        ++count;
    };
    for (const VehicleKind kind : {VehicleKind::RescueHelicopter, VehicleKind::PoliceHelicopter}) {
        if (!(kind == VehicleKind::RescueHelicopter ? rescue : watch)) continue;
        if (std::any_of(air.fleet.begin(), air.fleet.end(), [&](const Aircraft& a) {
                const Unit* u = at(w.vehicles, a.vehicle).unit != kNone ? &at(w.units, at(w.vehicles, a.vehicle).unit) : nullptr;
                return at(w.vehicles, a.vehicle).kind == kind && (a.incident == inc.id || (u && u->incident == inc.id));
            }))
            continue; // one is there or on its way
        Aircraft* best = nullptr;
        double least = 1e18;
        for (auto& a : air.fleet) {
            const Vehicle& v = at(w.vehicles, a.vehicle);
            if (v.kind != kind || v.unit == kNone || !airReady(at(w.units, v.unit), a)) continue;
            const Agency& ag = at(w.agencies, v.agency);
            const Capability cap = kind == VehicleKind::RescueHelicopter ? Capability::Medical : Capability::Patrol;
            if (!ag.can[idx(cap)] || (ag.id != inc.lead && w.law.enabled && !mayAssist(inc, ag, cap, false))) continue;
            const double d = apart(a.body.x, a.body.y, spot.x, spot.y);
            const physics::RotorSpec s = rotorSpec(v.kind);
            if (a.fuel < fuelHome(a, spot.x, spot.y) + 1.25 * s.burn * (d / s.cruise + 300)) continue;
            if (d < least) least = d, best = &a;
        }
        if (!best) continue;
        if (!flyable()) {
            refuse(air.stats.grounded);
            continue;
        }
        const Id unit = at(w.vehicles, best->vehicle).unit;
        if (kind == VehicleKind::RescueHelicopter) {
            const Id site = siteNear(spot.x, spot.y, kNearScene, best->vehicle);
            if (site == kNone) {
                refuse(air.stats.noSite);
                continue;
            }
            best->task = FlightTask::Rescue, best->site = site, best->incident = kNone;
            ++air.stats.rescues;
            commit(inc, unit);
        } else {
            ++air.stats.overwatches;
            watchFrom(*best, looks ? FlightTask::Search : FlightTask::Overwatch, spot.x, spot.y, inc.id,
                      (looks ? 110 : 45) * kMinute);
        }
    }
}

/// A crew goes up to circle over a place.
void Simulation::watchFrom(Aircraft& a, FlightTask task, double x, double y, Id incident, SimTime length) {
    Unit& u = at(w.units, at(w.vehicles, a.vehicle).unit);
    a.task = task, a.incident = incident, a.tx = x, a.ty = y;
    a.until = w.now + length;
    if (minds())
        for (Id p : u.crew) ++mind(p).chain, enter(p, DutyMode::Field, Activity::Patrol);
    setDuty(u, incident == kNone ? Duty::Patrol : Duty::Response);
    sendUnit(u.id, nodeNear(x, y), UnitStatus::Patrolling);
}

/// Once in a shift, by day and in fair weather, a police crew flies a round over the district that has least confidence.
bool Simulation::patrolFlight(const Unit& u) {
    Aircraft* a = u.vehicle == kNone ? nullptr : aircraftOf(u.vehicle);
    const Id shift = static_cast<Id>(u.shiftStart / kHour);
    const SimTime clock = w.now % kDay;
    if (!a || at(w.vehicles, u.vehicle).kind != VehicleKind::PoliceHelicopter || a->lastShift == shift || !flyable() ||
        clock < 8 * kHour || clock > 20 * kHour || !airReady(u, *a) || u.shiftEnds - w.now < 90 * kMinute)
        return false;
    const District* to = nullptr;
    for (const auto& d : w.districts)
        if (!d.roadNodes.empty() && (!to || d.confidence < to->confidence)) to = &d;
    if (!to) return false;
    const Node& n = at(w.nodes, at(to->roadNodes, w.aviation.rng.index(sizeOf(to->roadNodes))));
    a->lastShift = shift;
    ++w.aviation.stats.patrols;
    watchFrom(*a, FlightTask::Patrol, n.x, n.y, kNone, 14 * kMinute);
    return true;
}

// --- A flight ---------------------------------------------------------------------------------------------------------------

/// What sendUnit does for a crew with a helicopter. The crew walks to the machine first when it is somewhere else.
void Simulation::fly(Id unit, Id node, UnitStatus status, SimTime delay) {
    Unit& u = at(w.units, unit);
    Vehicle& v = at(w.vehicles, u.vehicle);
    Aircraft& a = *aircraftOf(v.id);
    u.status = status;
    u.node = nodeNear(a.body.x, a.body.y);
    if (status == UnitStatus::Returning) {
        a.task = FlightTask::Return, a.site = a.pad, a.incident = kNone;
    } else if (status == UnitStatus::Transporting) {
        a.task = FlightTask::Transport, a.incident = kNone;
        const Point2 door = goal_ != kNone ? doorOf(at(w.buildings, goal_)) : Point2{at(w.nodes, node).x, at(w.nodes, node).y};
        a.site = siteNear(door.x, door.y, 1e9, v.id);
    } else if (status == UnitStatus::Patrolling) {
        if (!searching(a.task)) a.task = FlightTask::Patrol, a.tx = at(w.nodes, node).x, a.ty = at(w.nodes, node).y;
        a.site = kNone;
    } else if (a.task != FlightTask::Rescue || a.site == kNone) {
        a.task = FlightTask::Rescue, a.incident = kNone;
        a.site = siteNear(at(w.nodes, node).x, at(w.nodes, node).y, 1e9, v.id);
    }
    if (a.site != kNone) a.tx = at(w.aviation.sites, a.site).x, a.ty = at(w.aviation.sites, a.site).y;
    a.height = std::max({clearOver(a.body.x, a.body.y, a.tx, a.ty, 60), a.floor + kLowest,
                         a.site == kNone ? clearOver(a.tx, a.ty, a.tx, a.ty, kCircle + 90) : 0}) +
               12 * static_cast<double>(&a - w.aviation.fleet.data()); // everybody has a height of their own
    if (!a.body.ground) {                                              // in the air already: a new destination
        a.phase = apart(a.body.x, a.body.y, a.tx, a.ty) < 40 || a.body.z < clearOver(a.body.x, a.body.y, a.body.x, a.body.y, 50)
                      ? FlightPhase::Climbing
                      : FlightPhase::Cruising;
        a.since = w.now;
        return;
    }
    if (a.site != kNone && apart(a.body.x, a.body.y, a.tx, a.ty) < 2) { // it stands there
        a.phase = FlightPhase::Stopping;
        a.since = w.now;
        nextFlightStep(a, w.now + 1);
        return;
    }
    if (a.body.rotor <= 0 && atBase(v)) // out of the station, over to the pad
        for (Id p : u.crew)
            if (Body& b = at(w.people, p).body; w.society.enabled && b.at.is(PlaceKind::Building, v.home))
                b.at = doorstep(v.home, p == u.crew[0] ? 0.5 : -0.5);
    a.phase = FlightPhase::Starting;
    delay = std::max(delay, w.society.enabled ? walkBack(unit) : 0);
    if (!w.society.enabled) board(u);
    a.since = w.now + delay;
    nextFlightStep(a, a.since + 1);
}

void Simulation::nextFlightStep(Aircraft& a, SimTime t) {
    a.step = t;
    schedule(t, EventType::FlightStep, a.vehicle);
}

void Simulation::flightStep(Id vehicle, Id what) {
    Aircraft* found = aircraftOf(vehicle);
    if (!found) return;
    Aircraft& a = *found;
    Vehicle& v = at(w.vehicles, vehicle);
    if (what == 1) { // nobody could fly it home
        if (a.phase != FlightPhase::Parked || v.unit != kNone || a.site == a.pad) return;
        const LandingSite& s = at(w.aviation.sites, a.pad);
        a.site = a.pad, a.body.x = s.x, a.body.y = s.y, a.body.z = a.floor = s.z;
        putVehicle(v, {PlaceKind::Point, nodeNear(s.x, s.y), s.x, s.y, a.body.yaw});
        v.history.push_back("Day " + std::to_string(w.now / kDay) + ": brought back to its pad by road");
        return turnround(a);
    }
    if (a.step != w.now) return; // of a flight that has been replaced
    const physics::RotorSpec s = rotorSpec(v.kind);
    auto& air = w.aviation;
    physics::FlightBody& b = a.body;
    const auto enterPhase = [&](FlightPhase p) { a.phase = p, a.since = w.now; };
    const double away = apart(b.x, b.y, a.tx, a.ty);

    physics::FlightControls c;
    c.yaw = b.yaw;
    const auto hold = [&](double z) { c.vz = std::clamp(0.45 * (z - b.z), -s.sink, s.climb); };
    const auto head = [&](double speed) { // towards the destination
        if (away < 1e-6) return;
        if (b.z < a.height - 15 && away > 1) { // not before it is above what stands in the way
            const double see = std::min(1.0, 400 / away);
            if (b.z < clearOver(b.x, b.y, b.x + see * (a.tx - b.x), b.y + see * (a.ty - b.y), 60) - kAbove / 2)
                speed = std::min(speed, 3.0);
        }
        c.vx = speed * (a.tx - b.x) / away, c.vy = speed * (a.ty - b.y) / away;
        if (away > 30) c.yaw = bearing(a.tx - b.x, a.ty - b.y);
    };
    switch (a.phase) {
    case FlightPhase::Parked:
        c.power = false;
        break;
    case FlightPhase::Starting:
        if (b.rotor >= 1) {
            if (v.place.kind != PlaceKind::None) putVehicle(v, {}); // from here on it takes up no room on the ground
            enterPhase(FlightPhase::Climbing);
            ++a.flights, ++v.trips, ++air.stats.flights;
        }
        break;
    case FlightPhase::Climbing: {
        c.vz = s.climb;
        if (b.z > a.floor + 15 && away > 30) c.yaw = bearing(a.tx - b.x, a.ty - b.y);
        if (b.z > std::min(a.height, clearOver(b.x, b.y, b.x, b.y, 50))) enterPhase(FlightPhase::Cruising);
        break;
    }
    case FlightPhase::Cruising: {
        const double below = clearOver(b.x, b.y, b.x + 6 * b.vx, b.y + 6 * b.vy, 40); // a wide turn leaves the direct line
        if (a.site == kNone) {
            if (away < kCircle + 60) {
                enterPhase(FlightPhase::Orbiting);
                break;
            }
            head(std::min(s.cruise, physics::arrivalSpeed(s, away - kCircle + 20) + kCircling));
            hold(std::max(a.height, below));
            break;
        }
        if (away < 350 && !siteFree(a.site, vehicle)) { // somebody has left something there
            const Id other = siteNear(a.tx, a.ty, 1e9, vehicle);
            if (other != kNone) {
                ++air.stats.diverted;
                a.site = other, a.tx = at(air.sites, other).x, a.ty = at(air.sites, other).y;
                break;
            }
        }
        const bool close = away < 120;
        head(physics::arrivalSpeed(s, away));
        hold(close ? std::min(a.height, clearOver(a.tx, a.ty, a.tx, a.ty, 130)) : std::max(a.height, below));
        if (away < 2 && b.speed() < 1.5) a.floor = at(air.sites, a.site).z, enterPhase(FlightPhase::Approaching);
        break;
    }
    case FlightPhase::Approaching: {
        c.vx = 0.5 * (a.tx - b.x), c.vy = 0.5 * (a.ty - b.y);
        const double over = b.z - a.floor;
        c.vz = away > 4 ? 0 : -std::clamp(0.3 * over, 0.7, s.sink);
        break;
    }
    case FlightPhase::Orbiting: {
        const double out = away - kCircle, nx = away > 1 ? (b.x - a.tx) / away : 1, ny = away > 1 ? (b.y - a.ty) / away : 0;
        const double in = std::clamp(-0.12 * out, -8.0, 8.0);
        c.vx = -ny * kCircling + nx * in, c.vy = nx * kCircling + ny * in;
        c.yaw = bearing(c.vx, c.vy);
        hold(std::min(a.height, clearOver(a.tx, a.ty, a.tx, a.ty, kCircle + 90) + 20));
        break;
    }
    case FlightPhase::Stopping:
        c.power = false;
        break;
    default:
        break;
    }

    const physics::Wind wind = windNow();
    const double x = b.x, y = b.y, rotorBefore = b.rotor;
    const bool grounded = b.ground;
    double impact = 0;
    for (int k = 0; k < kSubsteps; ++k) {
        impact = std::max(
            impact, physics::stepFlight(s, b, c, wind, a.floor - (a.phase == FlightPhase::Cruising ? 400 : 0), 1.0 / kSubsteps));
        a.fuel = std::max(0.0, a.fuel - physics::fuelFlow(s, b) / kSubsteps);
    }
    if (!b.ground) {
        const double metres = apart(x, y, b.x, b.y);
        a.hours += 1.0 / kHour, air.stats.hours += 1.0 / kHour;
        v.metres += metres, air.stats.metres += metres;
        v.condition = std::max(0.05, v.condition - 0.0009 / kHour);
    }

    if (a.phase == FlightPhase::Approaching && b.ground && !grounded) { // down
        ++air.stats.landings;
        air.stats.hardest = std::max(air.stats.hardest, impact);
        putVehicle(v, {PlaceKind::Point, nodeNear(b.x, b.y), b.x, b.y, b.yaw});
        enterPhase(FlightPhase::Stopping);
    }
    if (a.phase == FlightPhase::Stopping && b.rotor < 0.35) { // slow enough to get out
        enterPhase(FlightPhase::Parked);
        if (a.site == a.pad) turnround(a);
        a.task = FlightTask::None;
        if (b.rotor > 0) nextFlightStep(a, w.now + 1);
        if (v.unit == kNone) return;
        Unit& u = at(w.units, v.unit);
        u.node = nodeOf(v.place);
        return unitArrived(u.id); // may send it somewhere else: nothing of `a` is used after this
    }
    if (a.phase == FlightPhase::Parked && b.rotor <= 0 && rotorBefore >= 0) {
        a.step = -1;
        return;
    }
    nextFlightStep(a, w.now + 1);
    if (a.phase != FlightPhase::Parked && searching(a.task) && v.unit != kNone) watching(vehicle);
}

/// For one that gets no nearer: over whatever it is, and down somewhere else close by if it was to land.
void Simulation::otherCourse(Aircraft& a) {
    if (a.phase == FlightPhase::Cruising || a.phase == FlightPhase::Climbing) a.height += 40;
    if (a.site != kNone && a.site != a.pad) {
        const LandingSite& was = at(w.aviation.sites, a.site);
        Id other = kNone;
        double least = 400;
        for (Id i = 0; i < sizeOf(w.aviation.sites); ++i) {
            const LandingSite& s = at(w.aviation.sites, i);
            if (const double d = apart(s.x, s.y, was.x, was.y); i != a.site && d < least && siteFree(i, a.vehicle))
                least = d, other = i;
        }
        if (other != kNone)
            a.site = other, a.tx = at(w.aviation.sites, other).x, a.ty = at(w.aviation.sites, other).y,
            ++w.aviation.stats.diverted;
    }
    a.phase = FlightPhase::Climbing, a.since = w.now;
}

/// What a crew sees from above, and when it has seen enough.
void Simulation::watching(Id vehicle) {
    Aircraft& a = *aircraftOf(vehicle);
    auto& air = w.aviation;
    const Id unit = at(w.vehicles, vehicle).unit;
    Incident* inc = a.incident == kNone ? nullptr : &at(w.incidents, a.incident);
    const bool open = !inc || inc->status == IncidentStatus::Reported || inc->status == IncidentStatus::OnScene;
    const bool low = a.fuel < fuelHome(a, a.body.x, a.body.y);
    if (!open || low || !flyable() || w.now >= a.until) {
        air.stats.lowFuel += low;
        setDuty(at(w.units, unit), Duty::Standby);
        return sendUnit(unit, homeNode(at(w.vehicles, vehicle)), UnitStatus::Returning);
    }
    if (a.phase != FlightPhase::Orbiting || !inc || (w.now - a.since) % 20 != 10) return;
    if (inc->certainty < 1 && a.task == FlightTask::Overwatch) { // the control room hears what it looks like
        inc->reportedType = inc->type, inc->reportedSeverity = inc->severity, inc->certainty = 1;
        log(LogCategory::Incident, 1,
            at(w.vehicles, vehicle).callsign + " reports from above " + at(w.districts, inc->district).name + ": " +
                def(*inc).label + ".",
            at(w.vehicles, vehicle).agency, inc->id);
    }
    SearchEffort* s = a.task == FlightTask::Search ? searchFor(inc->id) : nullptr;
    if (!s || s->stage != SearchStage::Active) return;
    double x = 0, y = 0;
    const int hour = static_cast<int>(w.now % kDay / kHour);
    const double sees = hour >= 21 || hour < 6 ? 0.05 : 0.035; // somebody in the open is easier to find by their warmth at night
    if (missingAt(*s, x, y) && apart(x, y, a.tx, a.ty) < kCircle + 130 && air.rng.chance(sees * (0.4 + s->plain))) {
        ++air.stats.spotted;
        s->finder = at(w.units, unit).crew[0];
        return searchEnds(inc->id, SearchStage::Found);
    }
    if ((w.now - a.since) < 4 * kMinute) return;
    // On to the next part. Ground crews look elsewhere first after this.
    Sector* next = nullptr;
    double best = 0;
    for (auto& k : s->sectors) {
        const RoadSpot mid = streetSpot(k.edge, at(w.edges, k.edge).length / 2, 0);
        const double d = apart(mid.x, mid.y, a.tx, a.ty);
        if (d < kCircle + 60) k.weight *= 0.8;
        if (d < 150 || k.unit != kNone) continue;
        if (const double worth = k.weight * air.rng.range(0.6, 1); worth > best) best = worth, next = &k;
    }
    a.since = w.now;
    if (!next) return;
    const RoadSpot mid = streetSpot(next->edge, at(w.edges, next->edge).length / 2, 0);
    a.tx = mid.x, a.ty = mid.y;
    a.height =
        std::max({a.height, clearOver(a.body.x, a.body.y, a.tx, a.ty, 60), clearOver(a.tx, a.ty, a.tx, a.ty, kCircle + 90)});
    a.phase = FlightPhase::Cruising;
}

/// A helicopter that stands somewhere without anybody to fly it.
void Simulation::aircraftStranded(Id vehicle) {
    const Aircraft* a = aircraftOf(vehicle);
    if (a && a->phase == FlightPhase::Parked && a->site != a->pad)
        schedule(w.now + kBroughtBack, EventType::FlightStep, vehicle, 1);
}

/// The helicopter that takes over somebody from the ambulance crew that has treated them, or kNone.
Id Simulation::airliftFor(const Patient& p) {
    if (!w.aviation.enabled || p.harm < 0.35 || p.in.building != kNone) return kNone;
    for (auto& a : w.aviation.fleet) {
        const Vehicle& v = at(w.vehicles, a.vehicle);
        if (v.kind != VehicleKind::RescueHelicopter || v.unit == kNone || a.phase != FlightPhase::Parked) continue;
        const Unit& u = at(w.units, v.unit);
        if (u.id == p.unit || u.incident != p.incident || u.status != UnitStatus::OnScene || u.crew.empty() || engaged(u.id))
            continue;
        if (apart(a.body.x, a.body.y, whereLies(p).x, whereLies(p).y) > kNearScene + 60) continue;
        a.patient = p.id;
        return a.vehicle;
    }
    return kNone;
}

/// While somebody is being carried over, neither side leaves.
const Aircraft* Simulation::carrierOf(Id patient) const {
    for (const auto& a : w.aviation.fleet)
        if (a.patient == patient && at(w.society.patients, patient).stage == CareStage::Loading &&
            at(w.vehicles, a.vehicle).unit != kNone && at(w.units, at(w.vehicles, a.vehicle).unit).status == UnitStatus::OnScene)
            return &a;
    return nullptr;
}

} // namespace metro
