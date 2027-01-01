// SPDX-License-Identifier: Apache-2.0
#include "MetroCity.h"

#include "Establishment/Establishment.h"
#include "Establishment/View.h"
#include "World/Identity.h"
#include "World/Street.h"
#include "World/View.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <string_view>

namespace metrobridge {

namespace {
// Must agree with CityAssets/Specifications/bindings.json; Tests/simulation/test_unreal_sources.py compares the two.
constexpr const char* kVehicleAssets[] = {"patrol_car", "patrol_suv", "unmarked_car", "armoured_response", "ambulance", "fire_engine", "patrol_boat", "cutter_vessel", "sedan", "hatchback", "suv", "delivery_van", "city_bus", "tow_truck", "cutter_vessel", "command_vehicle", "forensic_van", "rescue_truck", "support_van", "armoured_rescue", "police_helicopter", "rescue_helicopter"};
constexpr std::string_view kUniforms[] = {"patrol", "plain", "traffic", "response", "public_order", "canine", "flight", "marine", "hazard", "rescue", "forensic", "medic", "technical"};
constexpr const char* kUniformAssets[] = {"municipal_officer", "investigative_agent", "traffic_officer", "response_officer", "public_order_officer", "canine_officer", "flight_officer", "marine_officer", "hazard_officer", "rescue_officer", "forensic_officer", "tactical_medic", "technical_officer"};
constexpr const char* kPeople[] = {"civilian_a", "civilian_b", "civilian_c", "civilian_d"};
// By physics::Material.
constexpr const char* kMaterialAssets[] = {"fracture_glass", "fracture_masonry", "fracture_concrete", "fracture_timber", "fracture_cladding", "fracture_asphalt", "fracture_cladding", "fracture_timber"};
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
    const metro::Simulation& sim = impl_->sim;
    const metro::World& w = sim.w;
    const metro::FidelityBudget budget;
    std::vector<Agent> out;
    for (const metro::EntityView& v : metro::visibleEntities(sim, x, y, metro::EntityBudget{})) {
        Agent a;
        a.key = v.key;
        a.person = v.person;
        a.agency = v.agency;
        a.x = v.x;
        a.y = v.y;
        a.heading = v.heading;
        const double away = std::hypot(v.x - x, v.y - y);
        a.fidelity = away <= budget.fullRadius ? 0 : away <= budget.reducedRadius ? 1 : 2;
        if (v.person) {
            const metro::Body& body = v.officer ? metro::at(w.people, v.id).body : metro::at(w.civilians, v.id).body;
            a.asset = kPeople[static_cast<size_t>(metro::identityOf(body.look).build) % std::size(kPeople)];
            if (v.officer && metro::at(w.people, v.id).equipped)
                for (size_t k = 0; k < std::size(kUniforms); ++k)
                    if (kUniforms[k] == metro::est::uniformOf(sim, v.id)) a.asset = kUniformAssets[k];
        } else {
            a.asset = kVehicleAssets[static_cast<size_t>(metro::at(w.vehicles, v.id).kind)];
            a.emergency = v.unit >= 0 && metro::at(w.units, v.unit).status == metro::UnitStatus::Responding;
        }
        out.push_back(std::move(a));
    }
    // Nearest first, people and vehicles together.
    std::sort(out.begin(), out.end(), [&](const Agent& a, const Agent& b) {
        const double u = std::hypot(a.x - x, a.y - y), v = std::hypot(b.x - x, b.y - y);
        return u != v ? u < v : a.key < b.key;
    });
    return out;
}

std::vector<Road> City::roads() const {
    const metro::World& w = impl_->sim.w;
    std::vector<Road> out;
    for (size_t i = 0; i < w.edges.size(); ++i) {
        const metro::Edge& e = w.edges[i];
        const metro::Node &a = metro::at(w.nodes, e.from), &b = metro::at(w.nodes, e.to);
        out.push_back({static_cast<int>(i), metro::kRoadKindNames[static_cast<size_t>(e.kind)], a.x, a.y, b.x, b.y, metro::roadWidth(e), e.closures > 0});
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

std::vector<Site> City::sites(double x, double y) const {
    const metro::World& w = impl_->sim.w;
    std::vector<Site> out;
    for (const metro::SiteView& v : metro::visibleSites(impl_->sim, x, y, metro::SiteBudget{})) {
        const metro::Damage& d = metro::at(w.damages, v.damage);
        Site s;
        s.id = d.id;
        s.stage = static_cast<int>(d.stage);
        s.kind = static_cast<int>(d.kind);
        s.target = d.target;
        s.x = v.x;
        s.y = v.y;
        s.severity = d.severity;
        s.material = kMaterialAssets[static_cast<size_t>(impl_->sim.materialOf(d.kind, d.target))];
        s.fire = v.effects.fire;
        s.smoke = v.effects.smoke;
        for (const metro::CellView& c : v.cells) s.parts.push_back({c.cell, c.x, c.y, c.z, c.width, c.height, c.heading, c.skin, c.body, c.repaired});
        for (const metro::physics::Piece& p : v.pieces) s.debris.push_back({kMaterialAssets[static_cast<size_t>(p.material)], p.size, p.x, p.y, p.z, p.yaw, p.tilt});
        s.props = v.props;
        out.push_back(std::move(s));
    }
    return out;
}
std::string City::sitesJson(double x, double y) const { return metro::sitesJson(impl_->sim, x, y, metro::SiteBudget{}); }

std::vector<Fixture> City::fixtures() const {
    const metro::World& w = impl_->sim.w;
    std::vector<char> broken(w.edges.size() * metro::kPropSlotCount);
    for (const metro::Damage& d : w.damages)
        if (d.kind == metro::TargetKind::Prop && d.cell < metro::kPropSlotCount && d.stage < metro::RecoveryStage::Inspection) broken[static_cast<size_t>(d.target) * metro::kPropSlotCount + static_cast<size_t>(d.cell)] = 1;
    std::vector<Fixture> out;
    for (size_t i = 0; i < w.edges.size(); ++i)
        for (int slot = 0; slot < metro::kPropSlotCount; ++slot) {
            const metro::Edge& e = w.edges[i];
            if (!e.points.empty() || !metro::hasProp(e, slot)) continue;
            const metro::StreetPoint p = metro::propPlace(w, e, slot);
            const bool gone = broken[i * metro::kPropSlotCount + static_cast<size_t>(slot)] != 0;
            out.push_back({std::string(metro::kPropSlots[slot].asset) + (gone ? "_broken" : ""), p.x, p.y, p.heading});
        }
    return out;
}

int City::cellNear(int kind, int target, double x, double y, double z) const {
    if (kind < 0 || kind >= static_cast<int>(metro::TargetKind::Count)) return -1;
    return metro::cellNear(impl_->sim, static_cast<metro::TargetKind>(kind), target, x, y, z);
}

std::string City::command(const std::string& name, int a, int b, int c, double x) {
    metro::Command order;
    order.type = metro::est::commandByName(name);
    order.a = a;
    order.b = b;
    order.c = c;
    order.x = x;
    if (order.type != metro::CommandType::Count) return impl_->sim.apply(order);
    return "unknown command " + name;
}

} // namespace metrobridge
