// SPDX-License-Identifier: Apache-2.0
// Parking spaces, and vehicles that stand still. Where the spaces are follows from the map alone; who stands in them is a fact
// about each vehicle.
#include "Institutions/Fleet.h"
#include "Physics/VehicleSweep.h"
#include "World/Simulation.h"
#include "World/Street.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr double kQuarter = 60; ///< a plot is this wide and deep, from the street centre lines to the lanes inside the block
constexpr double kStall = 2.9;  ///< width of a space at right angles to its lane
constexpr double kKerb = 6.8;   ///< length of a space along a lane or kerb
constexpr double kQuarterTurn = 1.5707963267948966;

SpaceKind kindFor(const Building& b, bool first) {
    if (b.agency != kNone) return first ? SpaceKind::Bay : SpaceKind::Staff;
    switch (b.kind) {
    case BuildingKind::Apartment:
        return SpaceKind::Residents;
    case BuildingKind::Shop:
        return SpaceKind::Customer;
    case BuildingKind::Hospital:
        return first ? SpaceKind::Staff : SpaceKind::Customer;
    default:
        return SpaceKind::Staff;
    }
}
bool heavy(VehicleKind k) {
    return k == VehicleKind::FireEngine || k == VehicleKind::ArmouredResponse || k == VehicleKind::RescueTruck ||
           k == VehicleKind::ArmouredRescue;
}
} // namespace

/// The marked spaces of an imported map, and for every building the garage that its doors on the street lead to.
void Simulation::importedParking(std::shared_ptr<Parking> made) {
    Parking& p = *made;
    const auto add = [&](const Space& s) {
        const Id id = sizeOf(p.spaces);
        if (s.building != kNone) at(p.ofBuilding, s.building).push_back(id);
        if (s.building == kNone || s.kind == SpaceKind::Customer) at(p.open, s.node).push_back(id);
        p.spaces.push_back(s);
    };
    for (const Lot& l : w.lots) {
        const Edge& e = at(w.edges, l.edge);
        Space s;
        s.edge = l.edge;
        s.along = l.along;
        s.side = l.side;
        s.node = l.along * 2 < e.length ? e.from : e.to;
        s.x = l.x, s.y = l.y, s.z = l.z, s.heading = l.heading;
        add(s);
    }
    for (const Building& b : w.buildings) {
        const Edge& e = at(w.edges, b.street);
        const RoadFoot foot = roadFoot(w, e, b.doorX, b.doorY);
        const RoadSpot mouth = roadSpot(e, foot.along, 0);
        Space s;
        s.building = b.id;
        s.edge = b.street;
        s.node = b.node;
        s.along = foot.along;
        const double away = std::max(foot.away, 0.1), in = std::min({b.width, b.depth, 9.0}) / 2;
        s.x = b.doorX + (b.doorX - mouth.x) / away * in; // just inside the doors
        s.y = b.doorY + (b.doorY - mouth.y) / away * in;
        s.z = b.z;
        s.heading = std::atan2(mouth.y - b.doorY, mouth.x - b.doorX);
        if (b.kind == BuildingKind::FireStation || b.kind == BuildingKind::PoliceStation ||
            b.kind == BuildingKind::PoliceHeadquarters) {
            s.kind = SpaceKind::EngineBay;
            const int count = std::clamp(static_cast<int>(std::max(b.width, b.depth) * 0.8 / 5.4), 2, 8);
            for (int k = 0; k < count; ++k) add(s);
        }
        s.level = -1;
        for (int k = 0; k < b.garage; ++k) {
            const bool own = b.agency != kNone;
            s.kind = b.kind == BuildingKind::House ? SpaceKind::Driveway
                     : k * 5 < b.garage * 2 && own ? SpaceKind::Bay
                                                   : kindFor(b, own && k * 5 < b.garage * 2);
            if (!own && b.kind != BuildingKind::House && k % 4 == 3) s.kind = SpaceKind::Customer;
            add(s);
        }
    }
    p.index(w.edges.size());
    parking_ = std::move(made);
    indexVehicles();
}

void Simulation::layoutParking() {
    auto made = std::make_shared<Parking>();
    Parking& p = *made;
    p.ofBuilding.resize(w.buildings.size());
    p.open.resize(w.nodes.size());
    if (!w.edges.empty() && !w.edges[0].points.empty()) return importedParking(std::move(made));
    std::vector<std::vector<std::pair<double, int>>> mouths(w.edges.size()); // metres along, side of the road

    const auto add = [&](Space s) {
        const Id id = sizeOf(p.spaces);
        if (s.building != kNone) at(p.ofBuilding, s.building).push_back(id);
        if (s.kind == SpaceKind::Customer || s.kind == SpaceKind::Public || s.kind == SpaceKind::Roadside)
            at(p.open, s.node).push_back(id);
        p.spaces.push_back(s);
    };
    /// The street that leaves node `n` along one axis toward `sign`, or kNone.
    const auto street = [&](Id n, bool alongX, double sign) {
        const Node& a = at(w.nodes, n);
        for (Id id : a.edges) {
            const Edge& e = at(w.edges, id);
            if (e.kind > RoadKind::Arterial) continue;
            const Node& b = at(w.nodes, e.from == n ? e.to : e.from);
            const double dx = b.x - a.x, dy = b.y - a.y;
            if (alongX ? dx * sign > 1 && std::abs(dy) < 1 : dy * sign > 1 && std::abs(dx) < 1) return id;
        }
        return kNone;
    };
    /// Joins a space to a street through `mouth`, which lies on the street's centre line.
    const auto open = [&](Space& s, Id n, Id e, Point2 mouth) {
        const Node& a = at(w.nodes, at(w.edges, e).from);
        s.edge = e;
        s.node = n;
        s.along = std::hypot(mouth.x - a.x, mouth.y - a.y);
    };
    const auto cut = [&](Id e, Point2 mouth, Point2 from) {
        const Node &a = at(w.nodes, at(w.edges, e).from), &b = at(w.nodes, at(w.edges, e).to);
        const double cross = (b.x - a.x) * (from.y - a.y) - (b.y - a.y) * (from.x - a.x);
        at(mouths, e).push_back({std::hypot(mouth.x - a.x, mouth.y - a.y), cross > 0 ? 1 : -1});
    };

    // Plots with a building: a row of spaces beside it and one behind it, reached by the lanes inside the block.
    for (const auto& b : w.buildings) {
        const Node& n = at(w.nodes, b.node);
        const double sx = b.x > n.x ? 1 : -1, sy = b.y > n.y ? 1 : -1;
        const Id across = street(b.node, true, sx), down = street(b.node, false, sy);
        if (across == kNone || down == kNone) continue;
        Space s;
        s.building = b.id;
        if (b.kind == BuildingKind::House) {
            const double x = b.x + sx * (b.width / 2 + 1.9), kerb = roadWidth(at(w.edges, across).kind) / 2;
            open(s, b.node, across, {x, n.y});
            cut(across, {x, n.y}, {x, b.y});
            s.kind = SpaceKind::Driveway;
            s.x = x;
            s.heading = -sy * kQuarterTurn;
            for (int k = 0; k < 2; ++k) s.y = n.y + sy * (kerb + 5.6 + 5.4 * k), add(s);
            continue;
        }
        const double laneX = n.x + sx * kQuarter, laneY = n.y + sy * kQuarter;
        for (const bool side : {true, false}) { // along the lane beside the building, then along the one behind it
            const double half = (side ? b.width : b.depth) / 2, face = std::abs(side ? b.x - n.x : b.y - n.y) + half;
            const bool angled = kQuarter - face >= 7.1;
            const double pitch = angled ? kStall : kKerb, length = side ? b.depth : b.width;
            const double off = face + (angled ? 3.1 : 1.6);
            const int count = static_cast<int>(length / pitch);
            s.kind = kindFor(b, side);
            s.ways = 1;
            const Id e = side ? across : down;
            const Point2 mouth = side ? Point2{laneX, n.y} : Point2{n.x, laneY};
            open(s, b.node, e, mouth);
            cut(e, mouth, {b.x, b.y});
            for (int k = 0; k < count; ++k) {
                const double t = (k - (count - 1) / 2.0) * pitch;
                s.x = side ? n.x + sx * off : b.x + t;
                s.y = side ? b.y + t : n.y + sy * off;
                s.heading = side ? (angled ? (sx > 0 ? 0 : 2 * kQuarterTurn) : -sy * kQuarterTurn)
                                 : (angled ? sy * kQuarterTurn : (sx > 0 ? 2 * kQuarterTurn : 0));
                s.way[0] = side ? Point2{laneX, s.y} : Point2{s.x, laneY};
                add(s);
            }
        }
        const Id front = streetInFront(b);
        const bool turned = front == down;
        if (b.kind == BuildingKind::FireStation || b.kind == BuildingKind::PoliceStation ||
            b.kind == BuildingKind::PoliceHeadquarters) { // doors for heavy vehicles in the front of the building
            const double wide = turned ? b.depth : b.width, deep = turned ? b.width : b.depth;
            const int count = std::max(1, static_cast<int>(wide * 0.8 / 5.4));
            s.kind = SpaceKind::EngineBay;
            for (int k = 0; k < count; ++k) {
                const double t = (k - (count - 1) / 2.0) * 5.4, in = std::max(0.0, deep / 2 - 6.5);
                s.x = turned ? b.x - sx * in : b.x + t;
                s.y = turned ? b.y + t : b.y - sy * in;
                s.heading = turned ? (sx > 0 ? 2 * kQuarterTurn : 0) : -sy * kQuarterTurn;
                s.ways = 0;
                const Point2 mouth = turned ? Point2{n.x, s.y} : Point2{s.x, n.y};
                open(s, b.node, front, mouth);
                cut(front, mouth, {b.x, b.y});
                add(s);
            }
        }
        // Underground garage, entered from the lane beside the building.
        const int columns = std::max(1, static_cast<int>((b.width - 4) / kStall)), level = 2 * columns;
        s.kind = b.agency != kNone ? SpaceKind::Bay : b.kind == BuildingKind::Apartment ? SpaceKind::Residents : SpaceKind::Staff;
        s.ways = 2;
        s.way[0] = {b.x + sx * (b.width / 2 - 1), b.y};
        s.way[1] = {laneX, b.y};
        open(s, b.node, across, {laneX, n.y});
        for (int k = 0; k < b.garage; ++k) {
            s.level = -1 - k / level;
            const int row = k % level / columns;
            s.x = b.x + (k % columns - (columns - 1) / 2.0) * kStall;
            s.y = b.y + (row ? 1 : -1) * (b.depth / 2 - 4);
            s.heading = (row ? 1 : -1) * kQuarterTurn;
            add(s);
        }
    }

    // Plots without a building are public car parks.
    std::vector<char> built(w.nodes.size() * 4);
    const auto quarter = [](double dx, double dy) { return (dx > 0 ? 1 : 0) + (dy > 0 ? 2 : 0); };
    for (const auto& b : w.buildings) {
        const Node& n = at(w.nodes, b.node);
        built[static_cast<size_t>(b.node) * 4 + static_cast<size_t>(quarter(b.x - n.x, b.y - n.y))] = 1;
    }
    for (Id id = 0; id < sizeOf(w.nodes); ++id)
        for (const double sy : {-1.0, 1.0})
            for (const double sx : {-1.0, 1.0}) {
                const Node& n = at(w.nodes, id);
                const Id across = street(id, true, sx), down = street(id, false, sy);
                if (across == kNone || down == kNone) continue;
                if (built[static_cast<size_t>(id) * 4 + static_cast<size_t>(quarter(sx, sy))]) continue;
                Space s;
                s.kind = SpaceKind::Public;
                const double laneX = n.x + sx * kQuarter;
                open(s, id, across, {laneX, n.y});
                cut(across, {laneX, n.y}, {laneX, n.y + sy});
                s.ways = 2;
                for (int row = 0; row < 4; ++row) {
                    const double aisle = row < 2 ? 20 : 41, off = aisle + (row % 2 ? 5.6 : -5.6);
                    for (int k = 0; k < 12; ++k) {
                        s.x = n.x + sx * (15 + kStall * k);
                        s.y = n.y + sy * off;
                        s.heading = (row % 2 ? 1 : -1) * sy * kQuarterTurn;
                        s.way[0] = {s.x, n.y + sy * aisle};
                        s.way[1] = {laneX, n.y + sy * aisle};
                        add(s);
                    }
                }
            }

    // The kerbs of ordinary streets, clear of junctions, entrances and lanes.
    for (Id id = 0; id < sizeOf(w.edges); ++id) {
        const Edge& e = at(w.edges, id);
        if (e.kind > RoadKind::Arterial) continue;
        const Node &a = at(w.nodes, e.from), &b = at(w.nodes, e.to);
        const double ux = (b.x - a.x) / e.length, uy = (b.y - a.y) / e.length, off = roadWidth(e.kind) / 2 - 1.1;
        for (const int side : {1, -1}) // the right-hand kerb of either direction
            for (double t = 24; t <= e.length - 24; t += kKerb) {
                bool free = true;
                for (const auto& [m, s] : at(mouths, id)) free &= s != side || std::abs(m - t) > 6;
                if (!free) continue;
                Space s;
                s.edge = id;
                s.along = t;
                s.side = side;
                s.node = t * 2 < e.length ? e.from : e.to;
                s.x = a.x + ux * t - uy * off * side;
                s.y = a.y + uy * t + ux * off * side;
                s.heading = std::atan2(uy * side, ux * side);
                add(s);
            }
    }
    p.index(w.edges.size());
    parking_ = std::move(made);
    indexVehicles();
}

/// Works out who stands where, after a load or a new layout.
void Simulation::indexVehicles() {
    plans_.clear();
    walled_ = false;
    taken_.assign(parking_->spaces.size(), kNone);
    reserved_.assign(parking_->spaces.size(), kNone);
    standing_.clear();
    stationaryLanes_.assign(w.edges.size(), {0, 0});
    for (const auto& v : w.vehicles) {
        if (v.bay != kNone && v.place.kind != PlaceKind::None) at(reserved_, v.bay) = v.id;
        if (v.mover != kNone) { // a space is held until the vehicle is out of it, and from when it turns in
            const Mover& m = at(w.movers, v.mover);
            if (m.stage != Stage::Network && m.stage != Stage::Arrive && m.from.kind == PlaceKind::Space)
                at(taken_, m.from.id) = v.id;
            if (m.stage != Stage::Network && m.stage != Stage::Depart && m.to.kind == PlaceKind::Space)
                at(taken_, m.to.id) = v.id;
            continue;
        }
        if (v.place.kind == PlaceKind::Space) at(taken_, v.place.id) = v.id;
        if (v.place.kind == PlaceKind::Point) addStanding(v);
    }
}

namespace {
// Both the routing index and inspection use the same geometry. Only a vehicle
// associated with a road's endpoint and standing within its interior is tested;
// intersection connectors require their own collision graph.
std::optional<double> sweepLane(const World& w, Id edge, Id from, VehicleKind kind, const Vehicle& v) {
    const auto& e = at(w.edges, edge);
    const auto& p = v.place;
    if (p.kind != PlaceKind::Point || (p.id != e.from && p.id != e.to) || isVessel(v.kind) || e.kind == RoadKind::Water ||
        e.length <= 0)
        return {};
    if (!e.points.empty()) { // one straight piece of the course after another
        const int side = from == e.from ? 0 : 1;
        if (side && e.oneWay()) return {};
        const RoadFoot foot = roadFoot(w, e, p.x, p.y);
        const double reach = vehicleLength(v.kind) / 2 + vehicleLength(kind) / 2 + 1;
        if (foot.away > roadWidth(e) + reach) return {};
        const physics::Footprint obstacle{p.x, p.y, p.heading, vehicleLength(v.kind) / 2, vehicleWidth(v.kind) / 2};
        for (size_t i = 1; i < e.points.size(); ++i) {
            const size_t k = side ? e.points.size() - i : i - 1; // in the direction of travel
            const double s0 = e.points[k].s, s1 = e.points[side ? k - 1 : k + 1].s;
            if (std::max(s0, s1) < foot.along - reach || std::min(s0, s1) > foot.along + reach) continue;
            const auto lane = [&](double s) { return roadSpot(e, s, (side ? -1 : 1) * roadColumn(e, s, false, side)); };
            const RoadSpot q0 = lane(s0), q1 = lane(s1);
            const double dx = q1.x - q0.x, dy = q1.y - q0.y;
            if (std::hypot(dx, dy) < 1e-6) continue;
            const physics::Footprint mover{q0.x, q0.y, std::atan2(dy, dx), vehicleLength(kind) / 2, vehicleWidth(kind) / 2};
            if (const auto hit = physics::sweepVehicle(mover, dx, dy, obstacle))
                return (side ? e.length - s0 : s0) + *hit * std::abs(s1 - s0);
        }
        return {};
    }
    const auto& a = at(w.nodes, from);
    const auto& b = at(w.nodes, from == e.from ? e.to : e.from);
    const double ux = (b.x - a.x) / e.length, uy = (b.y - a.y) / e.length;
    const double cut = std::min(9.0, e.length * 0.3);
    const double centre = (p.x - a.x) * ux + (p.y - a.y) * uy;
    if (centre < cut - 1e-6 || centre > e.length - cut + 1e-6) return {};
    const double offset = laneOffset(e.kind);
    const double length = e.length - 2 * cut;
    const double obstacleHalfLength = vehicleLength(v.kind) / 2, obstacleHalfWidth = vehicleWidth(v.kind) / 2;
    const double probeHalfWidth = vehicleWidth(kind) / 2;
    // Conservative lateral broad phase: the moving box has its longitudinal
    // axis aligned with the road, so only its half-width adds to the obstacle's
    // circumscribed radius. Avoid sqrt and trig for distant kerb stops.
    const double across = std::abs(-(p.x - a.x) * uy + (p.y - a.y) * ux - offset) - probeHalfWidth;
    if (across > 0 && across * across > obstacleHalfLength * obstacleHalfLength + obstacleHalfWidth * obstacleHalfWidth)
        return {};
    const physics::Footprint mover{a.x + ux * cut - uy * offset, a.y + uy * cut + ux * offset, std::atan2(uy, ux),
                                   vehicleLength(kind) / 2, probeHalfWidth};
    const physics::Footprint obstacle{p.x, p.y, p.heading, obstacleHalfLength, obstacleHalfWidth};
    const auto hit = physics::sweepVehicle(mover, ux * length, uy * length, obstacle);
    return hit ? std::optional<double>{*hit * length} : std::nullopt;
}
} // namespace

// Unlike a nearest-centre test, a sideways vehicle can occupy two lanes.
// A sedan footprint is the common proxy for the coarse routing cost.
std::vector<std::pair<Id, int>> Simulation::stationaryLanes(const Vehicle& v) const {
    const Place& p = v.place;
    std::vector<std::pair<Id, int>> result;
    if (isAircraft(v.kind)) return result; // a pad is never in a road
    if (p.kind != PlaceKind::Point || p.id < 0 || p.id >= sizeOf(w.nodes) || isVessel(v.kind)) return result;
    for (Id id : at(w.nodes, p.id).edges) {
        const auto& e = at(w.edges, id);
        for (int dir = 0; dir < 2; ++dir)
            if (sweepLane(w, id, dir == 0 ? e.from : e.to, VehicleKind::Sedan, v)) result.emplace_back(id, dir);
    }
    return result;
}

void Simulation::addStanding(const Vehicle& v) {
    standing_.insert(std::lower_bound(standing_.begin(), standing_.end(), v.id), v.id); // the same order after loading
    for (const auto& [edge, dir] : stationaryLanes(v)) ++at(stationaryLanes_, edge)[static_cast<size_t>(dir)];
}

void Simulation::removeStanding(const Vehicle& v) {
    const auto i = std::find(standing_.begin(), standing_.end(), v.id);
    // Only remove a count if this vehicle was actually standing.
    if (i == standing_.end()) return;
    for (const auto& [edge, dir] : stationaryLanes(v)) --at(stationaryLanes_, edge)[static_cast<size_t>(dir)];
    standing_.erase(i);
}

int Simulation::stationaryObstructions(Id edge, Id from) const {
    if (edge < 0 || edge >= sizeOf(stationaryLanes_)) return 0;
    const auto& e = at(w.edges, edge);
    if (from != e.from && from != e.to) return 0;
    return at(stationaryLanes_, edge)[e.from == from ? 0 : 1];
}

// Inspect the same footprint geometry used by routing, optionally with a
// different-sized vehicle. This snapshot does not move vehicles or change schedules.
Simulation::RoadClearance Simulation::roadClearance(Id edge, Id from, VehicleKind kind, Id ignoreVehicle) const {
    RoadClearance result;
    if (edge < 0 || edge >= sizeOf(w.edges) || kind < VehicleKind::PatrolCar || kind >= VehicleKind::Count || isVessel(kind))
        return result;
    const auto& e = at(w.edges, edge);
    if (e.kind == RoadKind::Water || e.length <= 0 || (from != e.from && from != e.to)) return result;
    result.length = e.points.empty() ? e.length - 2 * std::min(9.0, e.length * 0.3) : e.length;
    result.valid = true;
    for (Id id : standing_) {
        if (id == ignoreVehicle) continue;
        const auto& v = at(w.vehicles, id);
        if (v.mover != kNone) continue;
        if (const auto hit = sweepLane(w, edge, from, kind, v)) result.contacts.push_back({id, *hit});
    }
    std::sort(result.contacts.begin(), result.contacts.end(), [](const ClearanceContact& lhs, const ClearanceContact& rhs) {
        return lhs.distance != rhs.distance ? lhs.distance < rhs.distance : lhs.vehicle < rhs.vehicle;
    });
    return result;
}

// Fictional delay for manoeuvring around a stationary obstruction, capped per
// stretch. It is neither a real-world traffic calibration nor a full closure.
SimTime Simulation::obstructionDelay(Id edge, Id from) const { return 20 * std::min(6, stationaryObstructions(edge, from)); }

void Simulation::putVehicle(Vehicle& v, const Place& place) {
    if (v.place.kind == PlaceKind::Space && at(taken_, v.place.id) == v.id) at(taken_, v.place.id) = kNone;
    if (v.place.kind == PlaceKind::Point) removeStanding(v);
    v.place = place;
    v.stood = w.now;
    if (place.kind == PlaceKind::Space) at(taken_, place.id) = v.id;
    if (place.kind == PlaceKind::Point) addStanding(v);
    if (place.kind == PlaceKind::Space || place.kind == PlaceKind::Point) stepAside(v);
}

/// Gives a vehicle a space of its own at its home building. Later vehicles share the open spaces when there is none left.
void Simulation::assignBay(Vehicle& v) {
    const auto& own = at(parking_->ofBuilding, v.home);
    const bool agency = v.agency != kNone;
    int best = 0;
    for (Id s : own) {
        const Space& k = at(parking_->spaces, s);
        if (at(reserved_, s) != kNone) continue;
        int score;
        if (agency)
            score = heavy(v.kind) ? (k.kind == SpaceKind::EngineBay ? 9
                                     : k.kind == SpaceKind::Bay     ? 3
                                                                    : 1)
                                  : (k.kind == SpaceKind::Bay     ? 8
                                     : k.kind == SpaceKind::Staff ? 2
                                                                  : 1);
        else
            score = k.kind == SpaceKind::Driveway || k.kind == SpaceKind::Residents ? 5 : 0;
        if (k.level < 0) --score; // the garage fills last
        if (score > best) best = score, v.bay = s;
    }
    if (v.bay != kNone) at(reserved_, v.bay) = v.id;
}

/// The space a driver heads for, or kNone. `building` is where they are going, `works` that they belong there.
Id Simulation::findSpace(const Vehicle& v, Id building, Id node, bool works) const {
    const Parking& p = *parking_;
    const auto usable = [&](Id s) { return at(taken_, s) == kNone && (at(reserved_, s) == kNone || at(reserved_, s) == v.id); };
    if (v.bay != kNone && v.home == building && usable(v.bay)) return v.bay;
    double tx = at(w.nodes, node).x, ty = at(w.nodes, node).y;
    Id best = kNone;
    double nearest = 1e18;
    const auto consider = [&](Id s) {
        const Space& k = at(p.spaces, s);
        const double away = std::abs(k.x - tx) + std::abs(k.y - ty) - 12.0 * k.level;
        if (away < nearest && usable(s)) nearest = away, best = s;
    };
    if (building != kNone) {
        tx = at(w.buildings, building).x, ty = at(w.buildings, building).y;
        for (Id s : at(p.ofBuilding, building)) {
            const SpaceKind k = at(p.spaces, s).kind;
            if (k == SpaceKind::Customer || (works && (k == SpaceKind::Staff || k == SpaceKind::Residents))) consider(s);
        }
        if (best != kNone) return best;
    }
    // Streets and car parks, one ring of junctions after another.
    std::vector<Id> ring{node}, next, seen{node};
    for (int depth = 0; depth < 12 && !ring.empty(); ++depth) {
        next.clear();
        for (Id n : ring) {
            for (Id s : at(p.open, n)) consider(s);
            for (Id e : at(w.nodes, n).edges) {
                if (at(w.edges, e).kind > RoadKind::Arterial) continue;
                const Id other = at(w.edges, e).from == n ? at(w.edges, e).to : at(w.edges, e).from;
                if (std::find(seen.begin(), seen.end(), other) == seen.end()) seen.push_back(other), next.push_back(other);
            }
        }
        if (best != kNone && depth > 0) break;
        ring.swap(next);
    }
    return best;
}

/// A free length of kerbside lane near a junction, for vehicles that stop in the street: crews at work, buses, breakdowns.
Place Simulation::kerbAt(Id node, Id edge, double length) const {
    const Node& n = at(w.nodes, node);
    Place out{PlaceKind::Point, node, n.x, n.y, 0};
    if (n.edges.empty() || at(w.edges, n.edges[0]).kind == RoadKind::Water) {
        for (Id v : standing_) out.x += at(w.vehicles, v).place.id == node ? 25 : 0;
        return out;
    }
    std::vector<Id> choice;
    if (edge != kNone && at(w.edges, edge).kind != RoadKind::Water) choice.push_back(edge);
    for (Id e : n.edges)
        if (e != edge) choice.push_back(e);
    for (const Id id : choice) {
        const Edge& e = at(w.edges, id);
        const Node& b = at(w.nodes, e.from == node ? e.to : e.from);
        if (e.from != node && e.to != node) continue;
        if (!e.points.empty()) {
            // On the right of the way out of the junction, or before it where traffic only arrives.
            const bool out_ = e.from == node, back = !out_ && !e.oneWay();
            for (double t = 8 + length / 2; t < std::min(e.length - 2, 120.0); t += 3) {
                const double along = out_ ? t : e.length - t;
                const int side = back ? 1 : 0;
                const RoadSpot s = roadSpot(e, along, (side ? -1 : 1) * roadColumn(e, along, false, side));
                bool free = true;
                for (Id o : standing_) {
                    const Place& q = at(w.vehicles, o).place;
                    const double dx = q.x - s.x, dy = q.y - s.y, gap = (length + vehicleLength(at(w.vehicles, o).kind)) / 2 + 1;
                    free &= dx * dx + dy * dy > gap * gap;
                }
                if (free) return {PlaceKind::Point, node, s.x, s.y, s.heading + (side ? 2 * kQuarterTurn : 0)};
            }
            continue;
        }
        const double ux = (b.x - n.x) / e.length, uy = (b.y - n.y) / e.length, off = laneOffset(e.kind);
        for (double t = 11 + length / 2; t < std::min(e.length / 2, 90.0); t += 3) {
            const double x = n.x + ux * t - uy * off, y = n.y + uy * t + ux * off;
            bool free = true;
            for (Id s : standing_) {
                const Place& o = at(w.vehicles, s).place;
                const double dx = o.x - x, dy = o.y - y, gap = (length + vehicleLength(at(w.vehicles, s).kind)) / 2 + 1;
                free &= dx * dx + dy * dy > gap * gap; // not std::hypot, whose last bit depends on the compiler
            }
            if (free) return {PlaceKind::Point, node, x, y, std::atan2(uy, ux)};
        }
    }
    return out;
}

/// The main door, on the side of the street that the building faces.
Point2 Simulation::doorOf(const Building& b) const {
    if (b.street != kNone) return {b.doorX, b.doorY, b.z};
    const Id e = streetInFront(b);
    if (e == kNone) return {b.x, b.y};
    const Node &p = at(w.nodes, at(w.edges, e).from), &q = at(w.nodes, at(w.edges, e).to);
    if (std::abs(q.x - p.x) > std::abs(q.y - p.y)) return {b.x, b.y + (p.y < b.y ? -1 : 1) * (b.depth / 2 + 0.6)};
    return {b.x + (p.x < b.x ? -1 : 1) * (b.width / 2 + 0.6), b.y};
}

void Simulation::vehiclePosition(const Vehicle& v, double& x, double& y, double& heading, double* z) const {
    if (v.mover != kNone) return moverPosition(at(w.movers, v.mover), x, y, heading, z);
    if (isAircraft(v.kind))
        if (const Aircraft* a = aircraftOf(v.id)) {
            x = a->body.x, y = a->body.y, heading = a->body.yaw;
            if (z) *z = a->body.z;
            return;
        }
    if (const Crash* c = crashing(v.id)) { // still on its way to where it comes to rest
        placePosition(v.place, x, y, heading, z);
        for (const auto& p : c->parties) {
            if (p.vehicle != v.id) continue;
            const double t = static_cast<double>(w.now - c->t) * 10;
            const size_t k = 5 * static_cast<size_t>(t);
            if (k + 5 <= p.track.size()) x = p.track[k], y = p.track[k + 1], heading = p.track[k + 2];
        }
        return;
    }
    placePosition(v.place, x, y, heading, z);
}

void Simulation::placePosition(const Place& p, double& x, double& y, double& heading, double* z) const {
    if (z) *z = 0;
    heading = 0;
    x = y = 0;
    switch (p.kind) {
    case PlaceKind::Node:
        x = at(w.nodes, p.id).x, y = at(w.nodes, p.id).y;
        if (z) *z = at(w.nodes, p.id).z;
        break;
    case PlaceKind::Building: {
        const Building& b = at(w.buildings, p.id);
        const Point2 d = doorOf(b);
        x = d.x, y = d.y;
        if (z) *z = d.z;
        heading = std::atan2(d.y - b.y, d.x - b.x);
        break;
    }
    case PlaceKind::Space: {
        const Space& s = at(parking_->spaces, p.id);
        x = s.x, y = s.y, heading = s.heading;
        if (z) *z = s.z;
        break;
    }
    case PlaceKind::Vehicle:
        vehiclePosition(at(w.vehicles, p.id), x, y, heading, z);
        break;
    case PlaceKind::Point:
        x = p.x, y = p.y, heading = p.heading;
        if (z && p.id != kNone) { // the height of the nearest road at that junction
            double nearest = 1e18;
            for (Id id : at(w.nodes, p.id).edges) {
                const Edge& e = at(w.edges, id);
                if (e.points.empty()) continue;
                if (const RoadFoot f = roadFoot(w, e, x, y); f.away < nearest) nearest = f.away, *z = roadSpot(e, f.along, 0).z;
            }
        }
        break;
    default:
        break;
    }
}

/// The junction nearest to a place.
Id Simulation::nodeOf(const Place& p) const {
    switch (p.kind) {
    case PlaceKind::Building:
        return at(w.buildings, p.id).node;
    case PlaceKind::Space:
        return at(parking_->spaces, p.id).node;
    case PlaceKind::Vehicle: {
        const Vehicle& v = at(w.vehicles, p.id);
        if (isAircraft(v.kind) && v.place.kind == PlaceKind::None && aircraftOf(v.id))
            return nodeNear(aircraftOf(v.id)->body.x, aircraftOf(v.id)->body.y);
        return v.mover != kNone ? at(w.movers, v.mover).node : nodeOf(v.place);
    }
    default:
        return p.id;
    }
}

} // namespace metro
