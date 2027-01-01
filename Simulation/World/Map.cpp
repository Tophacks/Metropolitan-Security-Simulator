// SPDX-License-Identifier: Apache-2.0
// Deterministic city layout: one street grid per district, joined by the scenario's links.
#include "World/Simulation.h"
#include "World/Street.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {

constexpr const char* kAvenues[] = {"Alder",   "Beacon",   "Calder",  "Dunmore", "Elgin", "Fenwick", "Garrison",
                                    "Hollis",  "Inverary", "Juniper", "Kestrel", "Larch", "Marlowe", "Norwood",
                                    "Orchard", "Prescott", "Quarry",  "Rowan",   "Sable", "Thistle"};
constexpr const char* kOrdinals[] = {"First",      "Second",     "Third",     "Fourth",   "Fifth",    "Sixth",
                                     "Seventh",    "Eighth",     "Ninth",     "Tenth",    "Eleventh", "Twelfth",
                                     "Thirteenth", "Fourteenth", "Fifteenth", "Sixteenth"};

struct RoadClass {
    double speed, capacity;
};
RoadClass roadClass(RoadKind k) {
    switch (k) {
    case RoadKind::Street:
        return {11.1, 3};
    case RoadKind::Arterial:
        return {16.7, 6};
    case RoadKind::Highway:
        return {27.8, 14};
    case RoadKind::Bridge:
        return {19.4, 10};
    case RoadKind::Tunnel:
        return {19.4, 10};
    default:
        return {9.0, 50};
    }
}

/// Weights for house, apartment, shop, office, factory, warehouse, school.
std::array<double, 7> buildingMix(DistrictKind k) {
    switch (k) {
    case DistrictKind::Downtown:
        return {0.02, 0.30, 0.26, 0.38, 0, 0, 0.04};
    case DistrictKind::Residential:
        return {0.62, 0.20, 0.10, 0.03, 0, 0, 0.05};
    case DistrictKind::Industrial:
        return {0.05, 0.05, 0.08, 0.10, 0.42, 0.30, 0};
    case DistrictKind::Harbour:
        return {0.12, 0.22, 0.18, 0.10, 0.12, 0.26, 0};
    case DistrictKind::Airport:
        return {0.05, 0.05, 0.15, 0.25, 0.10, 0.40, 0};
    default:
        return {0.10, 0.25, 0.15, 0.45, 0, 0, 0.05};
    }
}

int floorsFor(BuildingKind k, DistrictKind d, Rng& r) {
    switch (k) {
    case BuildingKind::House:
        return r.between(1, 2);
    case BuildingKind::Apartment:
        return d == DistrictKind::Downtown ? r.between(8, 22) : r.between(3, 7);
    case BuildingKind::Office:
        return d == DistrictKind::Downtown ? r.between(10, 34) : r.between(3, 9);
    case BuildingKind::Shop:
        return r.between(1, 3);
    case BuildingKind::Hospital:
        return r.between(6, 9);
    case BuildingKind::PoliceHeadquarters:
    case BuildingKind::IntelligenceHeadquarters:
        return r.between(7, 11);
    case BuildingKind::GovernmentBuilding:
        return r.between(4, 8);
    case BuildingKind::OperationsCentre:
        return 4;
    case BuildingKind::PoliceStation:
        return 3;
    default:
        return r.between(1, 3);
    }
}

} // namespace

/// Lays out a city from an imported map: real streets, real buildings.
void Simulation::importMap() {
    const CityMap& map = *w.scenario.layout;
    landing.clear();
    for (const auto& p : map.landing) landing.push_back({p[0], p[1], p[2], p[3]});
    Rng& r = rng(Stream::World);
    const double scale = std::max(0.2, w.scenario.civilians / 500.0 / static_cast<double>(w.scenario.districts.size()));
    std::map<std::string, Id> districtOf;
    for (const auto& def : w.scenario.districts) {
        District d;
        d.id = districtOf[def.key] = sizeOf(w.districts);
        d.key = def.key;
        d.name = def.name;
        d.kind = static_cast<DistrictKind>(indexOfName(kDistrictKindNames, def.kind));
        d.representedResidents = def.representedResidents;
        d.confidence = r.range(0.55, 0.68);
        w.districts.push_back(std::move(d));
    }
    struct Bounds {
        double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
    };
    std::vector<Bounds> bounds(w.districts.size());
    for (const auto& j : map.junctions) {
        Node n;
        n.x = j.x;
        n.y = j.y;
        n.z = j.z;
        n.district = districtOf[j.district];
        n.control = j.control == "signals" ? Control::Signals : j.control == "stop" ? Control::Stop : Control::Open;
        at(w.districts, n.district).roadNodes.push_back(sizeOf(w.nodes));
        Bounds& b = at(bounds, n.district);
        b = {std::min(b.x0, n.x), std::min(b.y0, n.y), std::max(b.x1, n.x), std::max(b.y1, n.y)};
        w.nodes.push_back(std::move(n));
    }
    for (size_t i = 0; i < bounds.size(); ++i) {
        const Bounds& b = bounds[i];
        District& d = w.districts[i];
        if (b.x1 >= b.x0) d.x = b.x0, d.y = b.y0, d.width = b.x1 - b.x0, d.height = b.y1 - b.y0;
    }
    for (const auto& road : map.roads) {
        Edge e;
        e.from = road.a;
        e.to = road.b;
        e.district = districtOf[road.district];
        e.kind = static_cast<RoadKind>(indexOfName(kRoadKindNames, road.kind));
        e.speed = road.speed;
        e.lanes = road.lanes;
        e.capacity = std::max(1.0, roadClass(e.kind).capacity * scale * std::max(1, road.lanes[0]) / 2);
        e.condition = r.range(0.72, 1.0);
        e.name = road.name;
        e.course = road.course;
        e.props = road.props;
        const Id id = sizeOf(w.edges);
        at(w.nodes, e.from).edges.push_back(id);
        at(w.nodes, e.to).edges.push_back(id);
        at(w.districts, e.district).edges.push_back(id);
        w.edges.push_back(std::move(e));
    }
    layRoads(w);
    for (const auto& house : map.buildings) {
        Building b;
        b.id = sizeOf(w.buildings);
        b.district = districtOf[house.district];
        b.kind = static_cast<BuildingKind>(indexOfName(kBuildingKindNames, house.kind));
        b.x = house.x;
        b.y = house.y;
        b.z = house.z;
        b.heading = house.heading;
        b.width = house.width;
        b.depth = house.depth;
        b.floors = house.floors;
        b.doorX = house.doorX;
        b.doorY = house.doorY;
        b.street = house.road;
        b.model = house.model;
        const Edge& e = at(w.edges, b.street);
        b.node = roadFoot(w, e, b.doorX, b.doorY).along * 2 < e.length ? e.from : e.to;
        b.condition = b.sound = r.range(0.75, 1.0);
        b.value = b.width * b.depth * b.floors * (b.kind == BuildingKind::House ? 1500 : 2400);
        b.name = house.name;
        for (const auto& f : w.scenario.facilities) {
            if (house.facility.empty() || f.name != house.facility) continue;
            b.kind = static_cast<BuildingKind>(indexOfName(kBuildingKindNames, f.kind));
            b.name = f.name;
            for (size_t a = 0; a < w.scenario.agencies.size(); ++a)
                if (w.scenario.agencies[a].key == f.agency) b.agency = static_cast<Id>(a);
        }
        at(w.districts, b.district).buildings.push_back(b.id);
        w.buildings.push_back(std::move(b));
    }
    w.lots = map.spaces;
    openDoors();
}

/// Where the next house stands right before the main door, the door is put where somebody can come out: in the front as well or
/// in a side wall, as near to the street as possible.
void Simulation::openDoors() {
    for (auto& b : w.buildings) {
        const double c = std::cos(b.heading), s = std::sin(b.heading), hu = b.width / 2, hv = b.depth / 2;
        const auto world = [&](double u, double v) { return Point2{b.x + u * c - v * s, b.y + u * s + v * c}; };
        const auto free = [&](double u, double v, double nu, double nv) {
            for (const double out : {0.6, 1.2, 1.8})
                if (const Point2 p = world(u + out * nu, v + out * nv); !outside(p.x, p.y)) return false;
            return true;
        };
        const double dx = b.doorX - b.x, dy = b.doorY - b.y, u0 = dx * c + dy * s, v0 = dy * c - dx * s;
        const bool ends = std::abs(u0) / hu > std::abs(v0) / hv; // which wall the door is in
        if (free(u0, v0, ends ? std::copysign(1, u0) : 0, ends ? 0 : std::copysign(1, v0))) continue;
        const Edge& street = at(w.edges, b.street);
        const double middle = roadFoot(w, street, b.x, b.y).away;
        double least = middle + 0.99;
        for (int wall = 0; wall < 4; ++wall) {
            const double sign = wall % 2 ? 1 : -1, half = wall < 2 ? hv : hu;
            for (double along = 1 - half; along <= half - 1; along += 0.5) {
                const double u = wall < 2 ? sign * hu : along, v = wall < 2 ? along : sign * hv;
                if (!free(u, v, wall < 2 ? sign : 0, wall < 2 ? 0 : sign)) continue;
                const Point2 p = world(u, v);
                if (const double away = roadFoot(w, street, p.x, p.y).away; away < least)
                    least = away, b.doorX = p.x, b.doorY = p.y;
            }
        }
    }
}

void Simulation::buildMap() {
    if (w.scenario.layout) return importMap();
    Rng& r = rng(Stream::World);
    const double block = w.scenario.tuning.blockMetres;
    const double gap = block * 3;
    const double scale = std::max(0.2, w.scenario.civilians / 500.0 / static_cast<double>(w.scenario.districts.size()));

    // Column widths and row heights come from the largest district in each.
    std::map<int, double> columnWidth, rowHeight, columnX, rowY;
    for (const auto& d : w.scenario.districts) {
        columnWidth[d.column] = std::max(columnWidth[d.column], d.blocksX * block);
        rowHeight[d.row] = std::max(rowHeight[d.row], d.blocksY * block);
    }
    double offset = 0;
    for (const auto& [c, width] : columnWidth) columnX[c] = offset, offset += width + gap;
    offset = 0;
    for (const auto& [row, height] : rowHeight) rowY[row] = offset, offset += height + gap;

    auto addNode = [&](double x, double y, Id district) {
        w.nodes.push_back({x, y, district, {}});
        return sizeOf(w.nodes) - 1;
    };
    auto addEdge = [&](Id a, Id b, RoadKind kind, Id district, std::string name) {
        const RoadClass c = roadClass(kind);
        Edge e;
        e.from = a;
        e.to = b;
        e.district = district;
        e.kind = kind;
        e.length = std::hypot(at(w.nodes, a).x - at(w.nodes, b).x, at(w.nodes, a).y - at(w.nodes, b).y);
        e.speed = c.speed;
        e.capacity = std::max(1.0, c.capacity * scale);
        e.condition = r.range(0.72, 1.0);
        e.name = std::move(name);
        const Id id = sizeOf(w.edges);
        w.edges.push_back(std::move(e));
        at(w.nodes, a).edges.push_back(id);
        at(w.nodes, b).edges.push_back(id);
        if (kind != RoadKind::Water) at(w.districts, district).edges.push_back(id);
        return id;
    };

    for (const auto& def : w.scenario.districts) {
        District d;
        d.id = sizeOf(w.districts);
        d.key = def.key;
        d.name = def.name;
        d.kind = static_cast<DistrictKind>(indexOfName(kDistrictKindNames, def.kind));
        d.width = def.blocksX * block;
        d.height = def.blocksY * block;
        d.x = columnX[def.column] + (columnWidth[def.column] - d.width) / 2;
        d.y = rowY[def.row] + (rowHeight[def.row] - d.height) / 2;
        d.representedResidents = def.representedResidents;
        d.confidence = r.range(0.55, 0.68);
        w.districts.push_back(d);
        District& dist = w.districts.back();

        const int nx = def.blocksX + 1, ny = def.blocksY + 1;
        const Id first = sizeOf(w.nodes);
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) dist.roadNodes.push_back(addNode(d.x + i * block, d.y + j * block, d.id));
        const auto node = [&](int i, int j) { return first + j * nx + i; };
        const auto major = [](int i, int n) { return i == 0 || i == n - 1 || i == (n - 1) / 2; };
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i + 1 < nx; ++i)
                addEdge(node(i, j), node(i + 1, j), major(j, ny) ? RoadKind::Arterial : RoadKind::Street, d.id,
                        std::string(kOrdinals[j % 16]) + " Street");
        for (int i = 0; i < nx; ++i)
            for (int j = 0; j + 1 < ny; ++j)
                addEdge(node(i, j), node(i, j + 1), major(i, nx) ? RoadKind::Arterial : RoadKind::Street, d.id,
                        std::string(kAvenues[(i + d.id * 7) % 20]) + " Avenue");

        if (d.kind == DistrictKind::Harbour) {
            for (int i = 0; i < nx; ++i) dist.waterNodes.push_back(addNode(d.x + i * block, d.y + d.height + block, d.id));
            for (int i = 0; i + 1 < nx; ++i)
                addEdge(at(dist.waterNodes, i), at(dist.waterNodes, i + 1), RoadKind::Water, d.id, d.name + " Channel");
        }

        // Four lots per block. Facilities take lots first; the rest is filled from the district's mix.
        struct Plot {
            int i, j, quarter;
        };
        std::vector<Plot> lots;
        for (int j = 0; j < def.blocksY; ++j)
            for (int i = 0; i < def.blocksX; ++i)
                for (int q = 0; q < 4; ++q) lots.push_back({i, j, q});
        for (size_t i = lots.size(); i > 1; --i) std::swap(lots[i - 1], lots[static_cast<size_t>(r.index(static_cast<int>(i)))]);

        size_t used = 0;
        auto build = [&](BuildingKind kind, std::string name) {
            const Plot l = lots[used++];
            Building b;
            b.id = sizeOf(w.buildings);
            b.district = d.id;
            b.kind = kind;
            const int qx = l.quarter % 2, qy = l.quarter / 2;
            b.x = d.x + (l.i + (qx ? 0.73 : 0.27)) * block;
            b.y = d.y + (l.j + (qy ? 0.73 : 0.27)) * block;
            b.node = node(l.i + qx, l.j + qy);
            const bool small = kind == BuildingKind::House;
            b.width = block * (small ? r.range(0.12, 0.18) : r.range(0.26, 0.36));
            b.depth = block * (small ? r.range(0.12, 0.18) : r.range(0.26, 0.36));
            b.floors = floorsFor(kind, d.kind, r);
            b.condition = b.sound = r.range(0.75, 1.0);
            b.value = b.width * b.depth * b.floors * (small ? 1500 : 2400);
            b.name = name.empty() ? std::to_string(b.id + 100) + " " + at(w.edges, at(w.nodes, b.node).edges.front()).name
                                  : std::move(name);
            dist.buildings.push_back(b.id);
            w.buildings.push_back(std::move(b));
            return w.buildings.back().id;
        };
        for (const auto& f : w.scenario.facilities) {
            if (f.district != def.key || used >= lots.size()) continue;
            const Id b = build(static_cast<BuildingKind>(indexOfName(kBuildingKindNames, f.kind)), f.name);
            for (size_t a = 0; a < w.scenario.agencies.size(); ++a)
                if (w.scenario.agencies[a].key == f.agency) at(w.buildings, b).agency = static_cast<Id>(a);
        }
        const auto mix = buildingMix(d.kind);
        while (used < lots.size()) {
            if (r.chance(0.06)) { // open space
                ++used;
                continue;
            }
            double u = r.uniform();
            size_t k = 0;
            while (k + 1 < mix.size() && u >= mix[k]) u -= mix[k++];
            build(static_cast<BuildingKind>(k), {});
        }
    }

    // Links join the closest free nodes of two districts, preferring the middle of the facing sides.
    std::vector<Id> taken;
    for (const auto& l : w.scenario.links) {
        const District *a = nullptr, *b = nullptr;
        for (const auto& d : w.districts) {
            if (d.key == l.from) a = &d;
            if (d.key == l.to) b = &d;
        }
        const auto kind = static_cast<RoadKind>(indexOfName(kRoadKindNames, l.kind));
        const auto& from = kind == RoadKind::Water ? a->waterNodes : a->roadNodes;
        const auto& to = kind == RoadKind::Water ? b->waterNodes : b->roadNodes;
        double best = 1e18;
        Id p = kNone, q = kNone;
        for (Id i : from) {
            if (std::count(taken.begin(), taken.end(), i)) continue;
            for (Id j : to) {
                if (std::count(taken.begin(), taken.end(), j)) continue;
                const Node &m = at(w.nodes, i), &n = at(w.nodes, j);
                const double centre = std::abs(m.x - a->x - a->width / 2) + std::abs(m.y - a->y - a->height / 2);
                const double cost = std::hypot(m.x - n.x, m.y - n.y) + 0.05 * centre;
                if (cost < best) best = cost, p = i, q = j;
            }
        }
        if (p == kNone) continue;
        taken.push_back(p);
        taken.push_back(q);
        const char* suffix = kind == RoadKind::Bridge   ? " Bridge"
                             : kind == RoadKind::Tunnel ? " Tunnel"
                             : kind == RoadKind::Water  ? " Passage"
                                                        : " Expressway";
        addEdge(p, q, kind, a->id, a->name + "\u2013" + b->name + suffix);
    }
}

} // namespace metro
