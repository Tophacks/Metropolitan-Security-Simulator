// SPDX-License-Identifier: Apache-2.0
#include "World/Interior.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace metro {

namespace {
constexpr double kWall = 0.25, kAisle = kAisleWidth, kNarrowest = 3.2, kWidest = 8.5, kBand = 15, kStroll = 1.3,
                 kStairs = 9; ///< metres; m/s; metres of steps per floor
constexpr double kRightAngle = 1.5707963267948966;
using Kinds = std::vector<RoomKind>;

/// The rooms that a building needs, first on the ground floor and then on every floor above.
std::pair<Kinds, Kinds> programme(BuildingKind k) {
    using enum RoomKind;
    switch (k) {
    case BuildingKind::House:
        return {{Living, Kitchen}, {Bedroom, Bedroom, Bedroom}};
    case BuildingKind::Apartment:
        return {{Living, Kitchen, Bedroom, Store}, {Living, Kitchen, Bedroom, Living, Kitchen, Bedroom}};
    case BuildingKind::Shop:
        return {{Sales, Sales, Store}, {Office, Store, Staff}};
    case BuildingKind::Factory:
        return {{Workshop, Workshop, Workshop, Store}, {Office, Store, Staff}};
    case BuildingKind::Warehouse:
        return {{Store, Store, Store, Workshop}, {Store, Store, Office}};
    case BuildingKind::MaintenanceDepot:
        return {{Garage, Garage, Workshop, Store}, {Office, Staff, Store}};
    case BuildingKind::School:
        return {{Reception, Classroom, Classroom, Staff}, {Classroom, Classroom, Classroom, Classroom}};
    case BuildingKind::Hospital:
        return {{Reception, Treatment, Treatment, Ward, Staff}, {Ward, Ward, Ward, Treatment, Office}};
    case BuildingKind::PoliceStation:
        return {{Reception, Briefing, Equipment, Garage, Custody, Dispatch},
                {Office, Investigation, Staff, Interview, Command, Office}};
    case BuildingKind::PoliceHeadquarters:
    case BuildingKind::OperationsCentre:
        return {{Reception, Briefing, Equipment, Garage, Custody, Dispatch},
                {Investigation, Office, Command, Staff, Interview, Investigation, Office, Court}};
    case BuildingKind::IntelligenceHeadquarters:
        return {{Reception, Briefing, Equipment, Garage, Dispatch},
                {Investigation, Investigation, Office, Command, Staff, Interview}};
    case BuildingKind::GovernmentBuilding:
        return {{Reception, Court, Office, Briefing, Equipment, Garage, Dispatch, Custody},
                {Office, Investigation, Court, Command, Staff, Office}};
    case BuildingKind::MarineFacility:
        return {{Reception, Briefing, Equipment, Garage, Dispatch}, {Office, Staff, Investigation}};
    case BuildingKind::FireStation:
        return {{Garage, Garage, Equipment, Reception}, {Briefing, Staff, Bedroom, Office, Dispatch}};
    case BuildingKind::Prison:
        return {{Reception, Custody, Custody, Equipment, Briefing, Staff}, {Custody, Custody, Custody, Office}};
    default:
        return {{Reception, Office, Office, Staff}, {Office, Office, Court, Staff}};
    }
}

/// Furniture in rows that fits the room.
void furnish(Room& r) {
    using enum RoomKind;
    const double width = r.p1 - r.p0, depth = r.q1 - r.q0;
    const bool front = r.doorQ > r.q0 + 0.1; // the corridor is on the inner side
    // `u` along the room, `v` away from its door.
    const auto put = [&](double u, double v, double turn, const char* pose, const char* item, double ahead, double iw,
                         double id) {
        Seat s;
        const double sign = front ? -1 : 1;
        s.p = r.p0 + u, s.q = r.doorQ + sign * v;
        s.heading = sign * (kRightAngle + turn);
        s.pose = pose, s.item = item, s.iw = iw, s.id = id;
        s.ip = s.p + ahead * std::cos(s.heading), s.iq = s.q + ahead * std::sin(s.heading);
        r.spots.push_back(s);
    };
    /// Rows from `v0` on; people face away from the door, or towards it with `turn` = pi.
    const auto rows = [&](double du, double dv, double v0, double v1, double turn, const char* pose, const char* item,
                          double ahead, double iw, double id) {
        const int across = std::max(1, static_cast<int>((width - 0.6) / du)),
                  along = std::max(1, static_cast<int>((v1 - v0) / dv) + 1);
        for (int n = 0; n < along; ++n)
            for (int m = 0; m < across; ++m)
                put(width * (m + 0.5) / across, std::min(v0 + n * dv, depth - 0.6), turn, pose, item, ahead, iw, id);
    };
    const double turned = 2 * kRightAngle;
    switch (r.kind) {
    case Office:
    case Investigation:
    case Classroom:
    case Command:
        rows(2.0, 2.1, 1.3, depth - 1.4, 0, "sit", "desk", 0.75, 1.5, 0.75);
        break;
    case Dispatch:
        rows(1.8, 2.1, 1.3, depth - 1.4, 0, "sit", "console", 0.75, 1.6, 0.8);
        break;
    case Briefing:
        rows(0.95, 1.15, 1.2, depth - 2.6, 0, "sit", "chair", 0, 0.5, 0.5);
        put(width / 2, depth - 0.9, turned, "stand", "lectern", 0.5, 0.7, 0.45);
        break;
    case Equipment:
        rows(0.95, 3.0, depth - 1.0, depth - 1.0, 0, "stand", "locker", 0.6, 0.9, 0.5);
        break;
    case Garage:
    case Workshop:
        rows(2.6, 2.8, 1.6, depth - 1.6, 0, "stand", "workbench", 0.75, 2.0, 0.7);
        break;
    case Staff:
    case Kitchen:
    case Interview:
    case Court:
        for (const double side : {-1.0, 1.0})
            rows(1.7, 3.0, depth / 2 + side * 0.75, depth / 2 + side * 0.75, side > 0 ? turned : 0, "sit",
                 side < 0 ? "table" : "", 0.75, 1.5, 0.8);
        break;
    case Custody:
        rows(2.3, 9, std::max(1.4, depth - 1.2), depth - 1.2, 0, "sit", "bunk", 0, 0.9, 1.9);
        break;
    case Bedroom:
        rows(2.4, 9, depth - 1.3, depth - 1.3, 0, "lie", "bed", 0, 1.4, 2.0);
        break;
    case Ward:
        rows(2.2, 9, depth - 1.3, depth - 1.3, 0, "lie", "bed", 0, 0.95, 2.0);
        break;
    case Treatment:
        rows(2.6, 9, depth - 1.4, depth - 1.4, 0, "lie", "bed", 0, 0.8, 1.9);
        put(0.7, 1.0, 0, "stand", "", 0, 0, 0);
        put(width - 0.7, 1.0, 0, "stand", "", 0, 0, 0);
        break;
    case Living:
        rows(1.6, 9, depth - 1.0, depth - 1.0, turned, "sit", "sofa", 0, 1.5, 0.8);
        break;
    case Sales:
        rows(2.2, 2.0, 1.2, depth - 1.0, 0, "stand", "shelf", 0.6, 1.7, 0.45);
        break;
    case Store:
        rows(1.9, 2.0, 1.2, depth - 1.0, 0, "stand", "crate", 0.8, 1.2, 0.9);
        break;
    case Reception:
        rows(1.0, 9, depth - 0.8, depth - 0.8, turned, "sit", "chair", 0, 0.5, 0.5);
        put(width / 2, 1.0, 0, "stand", "counter", 0.6, std::min(2.4, width - 1), 0.6);
        break;
    default:
        put(width / 2, depth / 2, 0, "stand", "", 0, 0, 0);
        break;
    }
}
} // namespace

int Interior::find(RoomKind kind, int choice) const {
    const auto& all = ofKind[idx(kind)];
    return all.empty() ? -1 : all[static_cast<size_t>(choice) % all.size()];
}

Interior interiorOf(const Building& b) {
    using enum RoomKind;
    Interior r;
    const double c = std::cos(b.heading), s = std::sin(b.heading);
    const double dx = b.doorX - b.x, dy = b.doorY - b.y;
    double u = dx * c + dy * s, v = dy * c - dx * s; // the door as seen from the middle of the house
    if (b.doorX == 0 && b.doorY == 0) u = 0, v = -b.depth / 2;
    const bool side = std::abs(u) / b.width > std::abs(v) / b.depth; // the front is one of the ends
    const double sign = (side ? u : v) < 0 ? 1 : -1;                 // q leads away from the door
    r.length = side ? b.depth : b.width, r.depth = side ? b.width : b.depth;
    r.qx = side ? sign * c : -sign * s, r.qy = side ? sign * s : sign * c;
    r.px = r.qy, r.py = -r.qx;
    r.x = b.x - r.px * r.length / 2 - r.qx * r.depth / 2, r.y = b.y - r.py * r.length / 2 - r.qy * r.depth / 2, r.z = b.z;
    double p, q;
    r.toPlan(b.x + u * c - v * s, b.y + u * s + v * c, p, q);
    r.entry = std::clamp(p, 1.6, r.length - 1.6);
    r.floors = std::max(1, b.floors);
    // Deep houses have several corridors behind each other, joined by a passage that starts at the main door.
    const int bands = std::max(1, static_cast<int>(std::lround(r.depth / kBand)));
    const double band = r.depth / bands;
    for (int n = 0; n < bands; ++n) r.aisles.push_back(band * (n + 0.5));

    struct Strip {
        double from, to, q0, q1, door, aisle;
        Kinds kinds;
    };
    const auto [ground, above] = programme(b.kind);
    constexpr double gap = 1.5;
    Kinds waiting = ground;
    size_t more = 0;
    for (int f = 0; f < r.floors; ++f) {
        if (f > 0) waiting.insert(waiting.end(), above.begin(), above.end());
        std::vector<Strip> strips;
        const auto passage = [&](RoomKind kind, double q0, double q1, double door, double aisle) {
            r.rooms.push_back({kind, f, r.entry - gap, q0, r.entry + gap, q1, r.entry, door, aisle, {}});
        };
        for (int n = 0; n < bands; ++n) {
            const double middle = r.aisles[static_cast<size_t>(n)];
            for (const bool front : {true, false}) {
                const double q0 = front ? std::max(kWall, band * n) : middle + kAisle / 2;
                const double q1 = front ? middle - kAisle / 2 : std::min(r.depth - kWall, band * (n + 1));
                const double door = front ? q1 : q0;
                const bool street = front && n == 0, last = !front && n == bands - 1, whole = street && f > 0;
                const auto strip = [&](double from, double to) {
                    if (to - from >= kNarrowest) strips.push_back({from, to, q0, q1, door, middle, {}});
                };
                if (whole) {
                    strip(kWall, r.length - kWall);
                    continue;
                }
                strip(kWall, r.entry - gap), strip(r.entry + gap, r.length - kWall);
                passage(last ? Stairs : Hall, q0, q1, door, middle);
            }
        }
        // The next room goes where there is most space for each, as long as none gets too narrow. What is left goes one floor up,
        // and large floors get more of the same.
        for (;;) {
            Strip* best = nullptr;
            double most = kNarrowest;
            for (auto& t : strips)
                if (const double each = (t.to - t.from) / static_cast<double>(t.kinds.size() + 1); each >= most)
                    most = each, best = &t;
            const bool wide = std::any_of(strips.begin(), strips.end(), [](const Strip& t) {
                return t.kinds.empty() || (t.to - t.from) / static_cast<double>(t.kinds.size()) > kWidest;
            });
            if (!best || (waiting.empty() && !wide)) break;
            if (waiting.empty()) {
                best->kinds.push_back(above[more++ % above.size()]);
                continue;
            }
            best->kinds.push_back(waiting.front());
            waiting.erase(waiting.begin());
        }
        if (f > 0) waiting.clear();
        for (const auto& t : strips) {
            const double each = (t.to - t.from) / static_cast<double>(std::max<size_t>(1, t.kinds.size()));
            for (size_t n = 0; n < t.kinds.size(); ++n) {
                Room m;
                m.kind = t.kinds[n], m.floor = f;
                m.p0 = t.from + each * static_cast<double>(n), m.p1 = m.p0 + each;
                m.q0 = t.q0, m.q1 = t.q1, m.doorP = (m.p0 + m.p1) / 2, m.doorQ = t.door, m.aisle = t.aisle;
                furnish(m);
                r.rooms.push_back(std::move(m));
            }
        }
    }
    for (size_t i = 0; i < r.rooms.size(); ++i) r.ofKind[idx(r.rooms[i].kind)].push_back(static_cast<int>(i));
    return r;
}

IndoorSpot indoorAt(const Interior& plan, const Stay& s, SimTime now) {
    IndoorSpot out;
    if (s.room < 0 || s.room >= static_cast<int>(plan.rooms.size())) return {0, plan.entry, 0.6, kRightAngle, false};
    const Room& to = plan.rooms[static_cast<size_t>(s.room)];
    Seat goal;
    goal.p = (to.p0 + to.p1) / 2, goal.q = (to.q0 + to.q1) / 2;
    if (s.spot >= 0 && s.spot < static_cast<int>(to.spots.size())) goal = to.spots[static_cast<size_t>(s.spot)];
    if (s.spot == kFrontDoor) goal.p = plan.entry, goal.q = 0.3, goal.heading = -kRightAngle;
    out = {to.floor, goal.p, goal.q, goal.heading, false};

    struct Turn {
        int floor;
        double p, q, extra; ///< metres of stairs before it
    };
    std::array<Turn, 12> way{};
    size_t n = 0;
    const auto add = [&](int f, double p, double q, double extra = 0) { way[n++] = {f, p, q, extra}; };
    add(s.floor, s.p, s.q);
    const Room* from = nullptr;
    for (const auto& r : plan.rooms)
        if (r.floor == s.floor && s.p >= r.p0 && s.p <= r.p1 && s.q >= r.q0 && s.q <= r.q1) from = &r;
    if (from != &to) {
        double lane = plan.aisles[0]; // the corridor where they are, or the nearest
        for (const double a : plan.aisles)
            if (std::abs(a - s.q) < std::abs(lane - s.q)) lane = a;
        if (from) add(s.floor, from->doorP, from->doorQ), add(s.floor, from->doorP, lane = from->aisle);
        if (s.floor != to.floor) {
            const double in = plan.aisles.back() + kAisle / 2 + 1.2;
            add(s.floor, plan.entry, lane), add(s.floor, plan.entry, in);
            add(to.floor, plan.entry, in, kStairs * std::abs(to.floor - s.floor));
            add(to.floor, plan.entry, to.aisle);
        } else if (std::abs(lane - to.aisle) > 0.1) {
            add(to.floor, plan.entry, lane), add(to.floor, plan.entry, to.aisle);
        }
        add(to.floor, to.doorP, to.aisle), add(to.floor, to.doorP, to.doorQ);
    }
    add(to.floor, goal.p, goal.q);
    double left = static_cast<double>(std::max<SimTime>(0, now - s.since)) * kStroll;
    for (size_t i = 1; i < n; ++i) {
        const double dp = way[i].p - way[i - 1].p, dq = way[i].q - way[i - 1].q, length = std::hypot(dp, dq) + way[i].extra;
        if (left < length) {
            const double part = length > 0 ? left / length : 1;
            const int floor = part < 0.5 ? way[i - 1].floor : way[i].floor;
            const double climbed = part * (way[i].floor - way[i - 1].floor); // floors since the foot of the stairs
            const double climb = part < 0.5 ? climbed : climbed - (way[i].floor - way[i - 1].floor);
            return {floor, way[i - 1].p + part * dp,    way[i - 1].q + part * dq, std::atan2(dq, dp),
                    true,  std::clamp(climb, -0.5, 0.5)};
        }
        left -= length;
    }
    return out;
}

} // namespace metro
