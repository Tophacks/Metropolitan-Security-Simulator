// SPDX-License-Identifier: Apache-2.0
#include "MetroCity.h"

#include "World/View.h"

#include <cmath>
#include <iterator>
#include <limits>

namespace metrobridge {

namespace {
// Must agree with CityAssets/Specifications/bindings.json; Tests/simulation/test_unreal_sources.py compares the two.
constexpr const char* kVehicleAssets[] = {"patrol_car", "patrol_suv", "unmarked_car", "armoured_response", "ambulance", "fire_engine", "patrol_boat", "cutter_vessel"};
constexpr const char* kMoverAssets[] = {"sedan", "patrol_car", "city_bus", "delivery_van", "repair_van", "cutter_vessel"};
constexpr const char* kPeople[] = {"civilian_a", "civilian_b", "civilian_c", "civilian_d"};
constexpr const char* kCars[] = {"sedan", "hatchback", "suv"};

double roadWidth(metro::RoadKind k) {
    switch (k) {
    case metro::RoadKind::Arterial: return 15;
    case metro::RoadKind::Highway: return 24;
    case metro::RoadKind::Bridge: return 16;
    case metro::RoadKind::Tunnel: return 14;
    case metro::RoadKind::Water: return 40;
    default: return 9;
    }
}
} // namespace

struct City::Impl {
    metro::Simulation sim;
    double owed = 0; ///< fraction of a second not yet simulated
};

City::City() : impl_(std::make_unique<Impl>()) {}
City::~City() = default;

std::string City::create(const std::string& scenario, const std::string& incidentTypes, uint64_t seed) {
    metro::Scenario s;
    if (std::string problem = metro::loadScenario(scenario, incidentTypes, s); !problem.empty()) return problem;
    impl_->owed = 0;
    return impl_->sim.create(s, seed);
}
std::string City::load(const std::string& save) {
    impl_->owed = 0;
    return impl_->sim.load(save);
}
std::string City::save() const { return impl_->sim.save(); }

void City::advance(double seconds) {
    if (!(seconds > 0)) return;
    impl_->owed += seconds;
    const double whole = std::floor(impl_->owed);
    impl_->owed -= whole;
    impl_->sim.advance(static_cast<metro::SimTime>(whole));
}
int64_t City::now() const { return impl_->sim.w.now; }
std::string City::clock() const { return metro::clockText(impl_->sim.w.now); }
std::string City::stateJson() const { return metro::stateJson(impl_->sim); }
std::string City::mapJson() const { return metro::mapJson(impl_->sim); }
uint64_t City::hash() const { return impl_->sim.stateHash(); }

std::vector<Agent> City::agents(double x, double y) const {
    const metro::World& w = impl_->sim.w;
    std::vector<Agent> out;
    for (const metro::AgentView& v : metro::visibleAgents(impl_->sim, x, y, metro::FidelityBudget{})) {
        const metro::Mover& m = metro::at(w.movers, v.mover);
        if (m.mode == metro::TravelMode::Transit) continue; // inside a bus that is shown itself
        Agent a;
        a.key = v.mover;
        a.fidelity = static_cast<int>(v.fidelity);
        a.x = v.x;
        a.y = v.y;
        a.heading = v.heading;
        a.asset = kMoverAssets[static_cast<size_t>(v.kind)];
        const auto pick = static_cast<size_t>(v.owner);
        if (v.kind == metro::MoverKind::Civilian) {
            a.person = m.mode == metro::TravelMode::Walk;
            a.asset = a.person ? kPeople[pick % std::size(kPeople)] : kCars[pick % std::size(kCars)];
        } else if (v.kind == metro::MoverKind::Unit) {
            const metro::Unit& u = metro::at(w.units, v.owner);
            a.agency = u.agency;
            a.emergency = u.status == metro::UnitStatus::Responding;
            a.asset = kVehicleAssets[static_cast<size_t>(metro::at(w.vehicles, u.vehicle).kind)];
        }
        out.push_back(std::move(a));
    }
    return out;
}

std::vector<Road> City::roads() const {
    const metro::World& w = impl_->sim.w;
    std::vector<Road> out;
    for (size_t i = 0; i < w.edges.size(); ++i) {
        const metro::Edge& e = w.edges[i];
        const metro::Node &a = metro::at(w.nodes, e.from), &b = metro::at(w.nodes, e.to);
        out.push_back({static_cast<int>(i), metro::kRoadKindNames[static_cast<size_t>(e.kind)], a.x, a.y, b.x, b.y, roadWidth(e.kind), e.closures > 0});
    }
    return out;
}

std::vector<Lot> City::lots() const {
    const std::vector<Road> streets = roads();
    std::vector<Lot> out;
    for (const metro::Building& b : impl_->sim.w.buildings) {
        Lot l;
        l.id = b.id;
        l.agency = b.agency;
        l.floors = b.floors;
        l.asset = metro::kBuildingKindNames[static_cast<size_t>(b.kind)];
        l.x = b.x;
        l.y = b.y;
        l.width = b.width;
        l.depth = b.depth;
        l.condition = b.condition;
        l.stretch = b.kind <= metro::BuildingKind::School;
        double best = std::numeric_limits<double>::max(), dx = 0, dy = 1;
        for (const Road& r : streets) {
            if (r.kind == "water") continue;
            const double ex = r.x2 - r.x1, ey = r.y2 - r.y1, t = metro::clamp01(((b.x - r.x1) * ex + (b.y - r.y1) * ey) / (ex * ex + ey * ey));
            const double vx = r.x1 + ex * t - b.x, vy = r.y1 + ey * t - b.y, d = std::hypot(vx, vy);
            if (d < best) best = d, dx = vx, dy = vy;
        }
        l.front = std::abs(dx) > std::abs(dy) ? std::atan2(0.0, dx) : std::atan2(dy, 0.0);
        out.push_back(std::move(l));
    }
    return out;
}

std::vector<Site> City::sites() const {
    const metro::World& w = impl_->sim.w;
    std::vector<Site> out;
    for (const metro::Damage& d : w.damages) {
        if (d.stage == metro::RecoveryStage::Recorded) continue;
        Site s;
        s.id = d.id;
        s.stage = static_cast<int>(d.stage);
        s.severity = d.severity;
        s.props = metro::worksiteProps(d);
        if (d.kind == metro::TargetKind::Building) {
            const metro::Building& b = metro::at(w.buildings, d.target);
            s.building = b.id;
            s.x = b.x;
            s.y = b.y;
        } else if (d.kind == metro::TargetKind::Road) {
            const metro::Edge& e = metro::at(w.edges, d.target);
            const metro::Node &a = metro::at(w.nodes, e.from), &b = metro::at(w.nodes, e.to);
            s.road = d.target;
            s.x = (a.x + b.x) / 2;
            s.y = (a.y + b.y) / 2;
        } else continue;
        out.push_back(std::move(s));
    }
    return out;
}

std::string City::command(const std::string& name, int a, int b, int c, double x) {
    for (size_t i = 0; i < std::size(metro::kCommandNames); ++i)
        if (name == metro::kCommandNames[i]) {
            metro::Command order;
            order.type = static_cast<metro::CommandType>(i);
            order.a = a;
            order.b = b;
            order.c = c;
            order.x = x;
            return impl_->sim.apply(order);
        }
    return "unknown command " + name;
}

} // namespace metrobridge
