// SPDX-License-Identifier: Apache-2.0
// Journeys of residents and officers, door to door: on foot, by bus, or to their own car, in it, and from wherever they found a
// space. Also the first placing of everybody in a new city or an older save.
#include "Institutions/Fleet.h"
#include "World/Identity.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr double kFarFromCar = 900;        ///< metres that people walk to their car; beyond that they take a bus to it
constexpr SimTime kMuster = 100 * kMinute; ///< officers set out for a shift that starts within this time
/// Random numbers for one decision of one entity, so that journeys never disturb the streams of other subsystems.
Rng dice(uint64_t seed, SimTime t, Id id, uint64_t salt) {
    return Rng{seed ^ static_cast<uint64_t>(id + 1) * 0xD1B54A32D192ED03ull ^ static_cast<uint64_t>(t) * 0x9E3779B97F4A7C15ull ^
               salt * 0xA24BAED4963EE407ull};
}
double homeShare(const Building& b) {
    return b.kind == BuildingKind::House ? 1.0 : b.kind == BuildingKind::Apartment ? 1.0 + b.floors : 0.0;
}
} // namespace

Body& Simulation::bodyOf(MoverKind kind, Id id) {
    return kind == MoverKind::Officer ? at(w.people, id).body : at(w.civilians, id).body;
}

void Simulation::bodyPosition(const Body& b, double& x, double& y, double& heading, double* z) const {
    if (b.mover != kNone) return moverPosition(at(w.movers, b.mover), x, y, heading, z);
    placePosition(b.at, x, y, heading, z);
}

bool Simulation::worksAt(MoverKind kind, Id id, Id building) const {
    if (building == kNone) return false;
    if (kind == MoverKind::Officer) {
        const Person& p = at(w.people, id);
        return at(w.buildings, building).agency == p.agency || p.home == building;
    }
    if (kind == MoverKind::Civilian) return at(w.civilians, id).work == building || at(w.civilians, id).home == building;
    return true;
}

TravelMode Simulation::chooseMode(const Body& b, const Place& from, const Place& goal, Rng& r) const {
    double x, y, u, v, h;
    placePosition(from, x, y, h);
    placePosition(goal, u, v, h);
    const double metres = std::abs(x - u) + std::abs(y - v);
    const bool near = metres < 450 || (metres < 1100 && r.chance(0.5));
    const bool bus = !near && r.chance(0.28);
    if (b.car != kNone) {
        const Vehicle& c = at(w.vehicles, b.car);
        const bool gone = std::count(w.society.stolen.begin(), w.society.stolen.end(), b.car) > 0; // and nobody knows where
        if (!gone && c.status == VehicleStatus::Available && c.mover == kNone && c.condition > 0.1 &&
            (c.place.kind == PlaceKind::Space || c.place.kind == PlaceKind::Point)) {
            // Whoever came by car goes home by car.
            const bool out = goal.is(PlaceKind::Building, c.home) && !atBase(c);
            if (out) {
                double p, q;
                placePosition(c.place, p, q, h);
                if (std::abs(x - p) + std::abs(y - q) < kFarFromCar) return TravelMode::Drive;
            }
            if (!near && !bus) return TravelMode::Drive;
        }
    }
    return near ? TravelMode::Walk : TravelMode::Transit;
}

void Simulation::journey(MoverKind kind, Id id, const Place& goal, TravelMode mode, SimTime delay) {
    Body& b = bodyOf(kind, id);
    b.goal = goal;
    b.leg = mode == TravelMode::Drive ? Leg::ToCar : mode == TravelMode::Walk ? Leg::OnFoot : Leg::ByTransit;
    nextLeg(kind, id, delay);
}

void Simulation::nextLeg(MoverKind kind, Id id, SimTime delay) {
    Body& b = bodyOf(kind, id);
    Place to = b.goal;
    TravelMode mode = b.leg == Leg::ByTransit ? TravelMode::Transit : TravelMode::Walk;
    double speed = mode == TravelMode::Transit ? 0.55 : identityOf(b.look).pace / 1.4 * (0.6 + 0.4 * b.health);
    Id vehicle = kNone;
    if (b.leg == Leg::ToCar) {
        const Vehicle& c = at(w.vehicles, b.car);
        to = c.place;
        double x, y, u, v, h;
        placePosition(b.at, x, y, h);
        placePosition(to, u, v, h);
        if (std::abs(x - u) + std::abs(y - v) > kFarFromCar) mode = TravelMode::Transit, speed = 0.55;
    } else if (b.leg == Leg::Driving) {
        Vehicle& c = at(w.vehicles, b.car);
        const Id building = b.goal.kind == PlaceKind::Building ? b.goal.id : kNone, node = nodeOf(b.goal);
        const Id space = findSpace(c, building, node, worksAt(kind, id, building));
        if (space == kNone) ++w.unparked;
        to = space == kNone ? Place{PlaceKind::Node, node} : Place{PlaceKind::Space, space};
        mode = TravelMode::Drive;
        speed = 1;
        vehicle = b.car;
        c.driver = id;
        b.at = {PlaceKind::Vehicle, b.car};
    }
    const Place from = vehicle != kNone ? at(w.vehicles, vehicle).place : b.at;
    const Id mover = startMover(kind, id, from, to, mode, speed, false, delay, vehicle);
    bodyOf(kind, id).mover = mover;
    if (kind == MoverKind::Civilian) at(w.civilians, id).mover = mover;
}

void Simulation::legDone(const Mover& m) {
    Body& b = bodyOf(m.kind, m.owner);
    b.mover = kNone;
    if (m.kind == MoverKind::Civilian) at(w.civilians, m.owner).mover = kNone, at(w.civilians, m.owner).node = m.target;
    b.at = freeSpot(m.to, b.at);
    if (b.leg == Leg::ToCar) {
        const Vehicle& c = at(w.vehicles, b.car);
        const bool there = c.mover == kNone && c.status == VehicleStatus::Available &&
                           (c.place.kind == PlaceKind::Space || c.place.kind == PlaceKind::Point);
        b.leg = there ? Leg::Driving : Leg::ByTransit; // it broke down or was towed away in the meantime
        return nextLeg(m.kind, m.owner);
    }
    if (b.leg == Leg::Driving) {
        at(w.vehicles, m.vehicle).driver = kNone;
        b.leg = Leg::FromCar;
        return nextLeg(m.kind, m.owner);
    }
    b.leg = Leg::None;
    b.goal = {};
    if (m.kind == MoverKind::Officer) return officerMoves(m.owner);
    Civilian& c = at(w.civilians, m.owner);
    if (b.at.kind == PlaceKind::Building) c.node = at(w.buildings, b.at.id).node;
    civilianArrived(m.owner);
}

void Simulation::abandonJourney(Body& b) {
    if (b.mover == kNone) return;
    const Id mover = b.mover, vehicle = at(w.movers, mover).vehicle;
    Place here{PlaceKind::Point, at(w.movers, mover).node, 0, 0, 0};
    moverPosition(at(w.movers, mover), here.x, here.y, here.heading);
    if (vehicle != kNone) {
        haltVehicle(vehicle);
        at(w.vehicles, vehicle).driver = kNone;
        here.id = nodeOf(at(w.vehicles, vehicle).place);
    } else {
        stopMover(mover);
    }
    b.mover = kNone;
    b.leg = Leg::None;
    b.goal = {};
    b.at = here;
}

// --- Officers ---------------------------------------------------------------------------------------------------------------

bool Simulation::rostered(const Person& p, SimTime start) const {
    const int shift = static_cast<int>((start % kDay / kHour + 2) / 8 % 3);
    return p.shift == shift && (static_cast<int>(start / kDay) + p.id) % 7 < 5;
}

/// Where should this officer be now? If that is somewhere else, they set out. Asked at the turns of a shift and after every
/// journey, so a call at short notice or a cancelled shift is caught up with.
void Simulation::officerMoves(Id person) {
    Person& p = at(w.people, person);
    Body& b = p.body;
    if (b.mover != kNone || p.home == kNone || p.status == PersonStatus::Deceased || inCare(person)) return;
    if (p.unit != kNone) {
        const Unit& u = at(w.units, p.unit);
        const Vehicle& v = at(w.vehicles, u.vehicle);
        // During dispatch turnout the vehicle still counts as at base, although its crew has
        // already boarded. A scheduled commute check must not send that crew back into the station.
        if (u.mover != kNone || b.at.is(PlaceKind::Vehicle, v.id) || !atBase(v)) return;
    }
    Id want = p.home;
    if (p.status == PersonStatus::Active) {
        if (p.unit != kNone) {
            want = at(w.vehicles, at(w.units, p.unit).vehicle).home;
        } else if (p.onDuty) {
            want = p.station;
        } else if (p.leaveUntil <= w.now) {
            const SimTime next = endOfShift(w.now), clock = w.now % kDay;
            if (holdsPost(p) ? w.now / kDay % 7 < 5 && clock >= 7 * kHour && clock < 17 * kHour
                             : next - w.now <= kMuster && rostered(p, next))
                want = p.station;
        }
    }
    if (want == p.home) p.equipped = false; // it stays in the locker
    if (b.at.is(PlaceKind::Building, want)) return;
    const Place goal{PlaceKind::Building, want};
    Rng r = dice(w.seed, w.now, person, 1);
    journey(MoverKind::Officer, person, goal, chooseMode(b, b.at, goal, r));
}

bool Simulation::crewTogether(const Unit& u) const {
    const Vehicle& v = at(w.vehicles, u.vehicle);
    if (!atBase(v)) return true;
    for (Id p : u.crew)
        if (!at(w.people, p).body.at.is(PlaceKind::Building, v.home) || at(w.people, p).body.mover != kNone) return false;
    return true;
}

void Simulation::board(const Unit& u) {
    for (Id p : u.crew) at(w.people, p).body.at = {PlaceKind::Vehicle, u.vehicle}, at(w.people, p).equipped = true;
}

/// The crew gets out: into the station when the vehicle is in its bay, otherwise onto the pavement beside it.
void Simulation::alight(const Unit& u) {
    const Vehicle& v = at(w.vehicles, u.vehicle);
    double x, y, h;
    vehiclePosition(v, x, y, h);
    const double ux = std::cos(h), uy = std::sin(h);
    int k = 0;
    for (Id p : u.crew) {
        Body& b = at(w.people, p).body;
        if (atBase(v) && !isAircraft(v.kind)) {
            b.at = {PlaceKind::Building, v.home};
        } else if (!w.society.enabled || b.at.kind != PlaceKind::Point) { // whoever is out on foot already stays there
            // With parked cars beside the vehicle there is only room next to its doors.
            const bool doors = w.society.enabled;
            const DoorPlace door = vehicleDoor(v.kind, k);
            const double ahead = doors ? door.x : 1.4 - 1.5 * (k % 3), aside = doors ? door.y : 2.1 + 1.1 * (k / 3);
            if (doors && b.at.is(PlaceKind::Vehicle, v.id)) throughDoor(4 * int64_t{p} + 2, v.id, k, true, k / 2);
            b.at = {PlaceKind::Point, nodeOf(v.place), x + ux * ahead - uy * aside, y + uy * ahead + ux * aside, h};
        }
        ++k;
    }
}

// --- First placing ----------------------------------------------------------------------------------------------------------

void Simulation::giveCar(Body& b, Id home, Id civilian, Id officer, Rng& r) {
    Vehicle v;
    v.id = sizeOf(w.vehicles);
    v.home = home;
    v.owner = civilian;
    v.ownerOfficer = officer;
    const double u = r.uniform();
    v.kind = u < 0.45 ? VehicleKind::Sedan : u < 0.8 ? VehicleKind::Hatchback : VehicleKind::PrivateSuv;
    static constexpr char letters[] = "ABCDEFGHJKLMNPRSTVWXYZ";
    const int n = v.id * 7919 % 1000;
    for (int k : {v.id % 22, v.id / 22 % 22, v.id / 484 % 22}) v.callsign += letters[k];
    v.callsign += '-' + std::string(n < 10 ? "00" : n < 100 ? "0" : "") + std::to_string(n);
    v.condition = r.range(0.55, 1.0);
    v.metres = r.range(2e6, 1.8e8);
    v.lastService = w.now;
    assignBay(v);
    if (v.bay == kNone) return; // nowhere to keep one
    w.vehicles.push_back(v);
    b.car = v.id;
    // A visitor may be standing in the bay just now.
    const Id node = at(w.buildings, home).node, space = at(taken_, v.bay) == kNone ? v.bay : findSpace(v, home, node, true);
    putVehicle(w.vehicles.back(), space == kNone ? kerbAt(node, kNone, vehicleLength(v.kind)) : Place{PlaceKind::Space, space});
}

void Simulation::settleOfficer(Person& p, Rng& r) {
    const Agency& ag = at(w.agencies, p.agency);
    if (ag.facilities.empty()) return;
    // Members report to the stations in proportion to the seats in the vehicles kept there.
    std::vector<Id> seats;
    for (Id v : ag.vehicles)
        for (int k = 0; k < crewSize(at(w.vehicles, v).kind); ++k) seats.push_back(at(w.vehicles, v).home);
    if (seats.empty()) seats = ag.facilities;
    p.station = at(seats, static_cast<Id>(r.index(sizeOf(seats))));
    p.body.look = static_cast<int>(r.next() & 0x7fffffff);
    std::vector<double> sum;
    double total = 0;
    const Id near = at(w.buildings, p.station).district;
    for (const auto& b : w.buildings) sum.push_back(total += homeShare(b) * (b.district == near ? 4 : 1));
    if (total <= 0) return;
    const double u = r.uniform() * total;
    p.home =
        static_cast<Id>(std::min<std::ptrdiff_t>(std::upper_bound(sum.begin(), sum.end(), u) - sum.begin(), sizeOf(sum) - 1));
}

/// Puts everybody and everything somewhere. A new city starts from it, and an older save, which knew only junctions, is brought
/// up to date by it.
void Simulation::settle() {
    Rng r = dice(w.seed, 0, 0, 7);
    std::vector<int> cars(w.buildings.size()), staff(w.buildings.size());
    std::vector<char> drives(w.civilians.size()), commutes(w.people.size());
    for (auto& c : w.civilians) {
        c.body.look = static_cast<int>(r.next() & 0x7fffffff);
        const bool house = at(w.buildings, c.home).kind == BuildingKind::House;
        if (r.chance(house ? 0.8 : 0.5) && (!house || at(cars, c.home) < 2)) at(drives, c.id) = 1, ++at(cars, c.home);
        if (c.work != kNone) ++at(staff, c.work);
    }
    for (auto& p : w.people) {
        settleOfficer(p, r);
        if (p.home == kNone) continue;
        const bool house = at(w.buildings, p.home).kind == BuildingKind::House;
        if (r.chance(0.75) && (!house || at(cars, p.home) < 2)) at(commutes, p.id) = 1, ++at(cars, p.home);
        ++at(staff, p.station);
    }
    for (const auto& v : w.vehicles) at(staff, v.home) += 3;
    for (auto& b : w.buildings)      // what the plot itself cannot hold goes underground
        b.garage = b.street != kNone // an imported plot has no marked spaces of its own, but its streets have
                       ? (b.kind == BuildingKind::House ? 2
                          : b.agency != kNone           ? at(staff, b.id) / 2 + 4
                                                        : (at(cars, b.id) + at(staff, b.id) / 2 + 1) / 2)
                       : b.kind == BuildingKind::House       ? 0
                         : b.kind == BuildingKind::Apartment ? std::max(0, at(cars, b.id) - 8)
                                                             : std::max(0, at(staff, b.id) / 2 - 6);
    layoutParking();

    for (auto& v : w.vehicles) { // so far only the agencies' own
        if (isAircraft(v.kind)) {
            baseAircraft(v);
            continue;
        }
        assignBay(v);
        if (v.status == VehicleStatus::WrittenOff && v.unit == kNone) continue;
        const Id node = homeNode(v);
        const Id space = isVessel(v.kind) ? kNone : findSpace(v, v.home, node, true);
        putVehicle(v, space == kNone ? kerbAt(node, kNone, vehicleLength(v.kind)) : Place{PlaceKind::Space, space});
    }
    for (auto& c : w.civilians) {
        if (at(drives, c.id)) giveCar(c.body, c.home, c.id, kNone, r);
        if (c.inside != kNone) c.body.at = {PlaceKind::Building, c.inside};
    }
    for (auto& p : w.people) {
        if (p.home == kNone) continue;
        if (at(commutes, p.id)) giveCar(p.body, p.home, kNone, p.id, r);
        const bool there =
            p.unit != kNone || p.onDuty || (p.status == PersonStatus::Active && w.now == 0 && rostered(p, 0) && !holdsPost(p));
        p.body.at = {PlaceKind::Building, p.unit != kNone ? at(w.vehicles, at(w.units, p.unit).vehicle).home
                                          : there         ? p.station
                                                          : p.home};
        if (there && p.body.car != kNone) { // the car came along
            Vehicle& car = at(w.vehicles, p.body.car);
            if (const Id s = findSpace(car, p.body.at.id, at(w.buildings, p.body.at.id).node, true); s != kNone)
                putVehicle(car, {PlaceKind::Space, s});
        }
    }

    // Service vehicles.
    std::vector<Id> depots;
    for (const auto& b : w.buildings)
        if (b.kind == BuildingKind::MaintenanceDepot || b.kind == BuildingKind::Warehouse || b.kind == BuildingKind::Factory)
            depots.push_back(b.id);
    for (const auto& b : w.buildings)
        if (depots.empty() && b.kind >= BuildingKind::Shop) depots.push_back(b.id);
    const auto depot = [&](int k) { return depots.empty() ? Id{0} : at(depots, static_cast<Id>(k % sizeOf(depots))); };
    const auto enlist = [&](std::vector<ServiceVehicle>& list, VehicleKind kind, const char* name) {
        for (int k = 0; k < sizeOf(list); ++k) {
            const Id v = addServiceVehicle(kind, depot(k), name + std::to_string(k + 1));
            at(list, k).vehicle = v;
            const Id node = at(list, k).node;
            const Id space = kind == VehicleKind::DeliveryVan ? findSpace(at(w.vehicles, v), kNone, node, false) : kNone;
            putVehicle(at(w.vehicles, v),
                       space == kNone ? kerbAt(node, kNone, vehicleLength(kind)) : Place{PlaceKind::Space, space});
        }
    };
    enlist(w.buses, VehicleKind::CityBus, "Bus ");
    enlist(w.vans, VehicleKind::DeliveryVan, "Van ");
    enlist(w.vessels, VehicleKind::CargoVessel, "Vessel ");
    for (int k = 0; k < 1 + sizeOf(w.districts) / 3; ++k) {
        ServiceVehicle t;
        const Id home = depot(k);
        t.node = at(w.buildings, home).node;
        t.district = at(w.buildings, home).district;
        t.vehicle = addServiceVehicle(VehicleKind::RecoveryTruck, home, "Recovery " + std::to_string(k + 1));
        Vehicle& v = at(w.vehicles, t.vehicle);
        assignBay(v);
        const Id space = findSpace(v, home, t.node, true);
        putVehicle(v, space == kNone ? kerbAt(t.node, kNone, vehicleLength(v.kind)) : Place{PlaceKind::Space, space});
        w.tows.push_back(t);
    }

    // Trips that an older save caught on the way go on from where they are.
    for (Id i = 0; i < sizeOf(w.movers); ++i) {
        Mover& m = at(w.movers, i);
        if (!m.active) continue;
        m.from = {PlaceKind::Node, m.node};
        m.to = {PlaceKind::Node, m.target};
        if (m.kind == MoverKind::Civilian) {
            Civilian& c = at(w.civilians, m.owner);
            c.body.goal = {PlaceKind::Building, c.destination};
            c.body.mover = i;
            c.body.at = m.from;
            m.to = c.body.goal;
            if (m.mode == TravelMode::Drive && c.body.car == kNone) m.mode = TravelMode::Transit;
            c.body.leg = m.mode == TravelMode::Drive ? Leg::Driving : m.mode == TravelMode::Walk ? Leg::OnFoot : Leg::ByTransit;
            if (m.mode == TravelMode::Drive) m.vehicle = c.body.car, c.body.at = {PlaceKind::Vehicle, c.body.car};
        } else if (m.kind == MoverKind::Unit) {
            const Unit& u = at(w.units, m.owner);
            m.vehicle = u.vehicle;
        } else if (m.kind != MoverKind::Works) {
            m.vehicle = at(m.kind == MoverKind::Bus        ? w.buses
                           : m.kind == MoverKind::Delivery ? w.vans
                                                           : w.vessels,
                           m.owner)
                            .vehicle;
        }
        if (m.vehicle == kNone) continue;
        Vehicle& v = at(w.vehicles, m.vehicle);
        putVehicle(v, m.from);
        v.mover = i;
        if (m.kind == MoverKind::Civilian ||
            (m.kind == MoverKind::Unit && at(w.units, m.owner).status == UnitStatus::Returning)) {
            const Id goal = m.kind == MoverKind::Civilian ? at(w.civilians, m.owner).destination : v.home;
            if (const Id s = isVessel(v.kind) ? kNone : findSpace(v, goal, m.target, true); s != kNone)
                m.to = {PlaceKind::Space, s};
        }
    }
    for (auto& e : w.edges) e.load = 0;
    for (auto& m : w.movers) {
        m.on = kNone;
        if (m.active && m.mode == TravelMode::Drive && m.step < sizeOf(m.path)) carry(m, at(m.path, m.step));
    }
    for (auto& u : w.units) {
        if (u.status == UnitStatus::OffDuty || u.vehicle == kNone) continue;
        Vehicle& v = at(w.vehicles, u.vehicle);
        if (u.mover == kNone && u.status != UnitStatus::Station) putVehicle(v, kerbAt(u.node, kNone, vehicleLength(v.kind)));
        if (u.mover != kNone || u.status == UnitStatus::Patrolling)
            board(u);
        else if (u.status == UnitStatus::OnScene)
            alight(u);
    }
    for (auto& c : w.civilians)
        if (c.state == CivilianState::Hospital)
            for (const auto& b : w.buildings)
                if (b.kind == BuildingKind::Hospital) c.body.at = {PlaceKind::Building, b.id};
    indexVehicles();
    for (const auto& p : w.people) schedule(w.now + p.id % 20 * kMinute, EventType::OfficerMoves, p.id);
}

} // namespace metro
