// SPDX-License-Identifier: Apache-2.0
// People who cannot get out by themselves, and fires. Crews look for those who are trapped, free them and hand them to the
// medical crews; water takes the heat out of a fire. These are game-level abstractions: work, skill, time and luck.
#include "Institutions/Fleet.h"
#include "World/Identity.h"
#include "World/Simulation.h"
#include "World/Street.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr double kEmbers = 0.04;         ///< a fire below this is out
constexpr double kRescueSlice = 60;      ///< seconds of work before somebody looks up
constexpr SimTime kTooLong = 10 * kHour; ///< after which heavy machinery ends it, one way or the other
} // namespace

/// Somebody who is hurt and cannot be reached yet.
void Simulation::trap(Id patient, Id incident, TrapKind kind, Id vehicle, Id building, double seconds) {
    if (patient == kNone) return;
    const Patient& p = at(w.society.patients, patient);
    Trapped k;
    k.patient = patient, k.incident = incident, k.kind = kind, k.vehicle = vehicle, k.building = building;
    k.t = w.now, k.work = seconds;
    if (kind == TrapKind::Vehicle || kind == TrapKind::Water) k.found = w.now; // everybody can see where they are
    Place& here = p.officer != kNone ? at(w.people, p.officer).body.at : at(w.civilians, p.civilian).body.at;
    if (kind == TrapKind::Vehicle)
        here = {PlaceKind::Vehicle, vehicle};
    else if (building != kNone)
        here = doorstep(building), here.x -= 3.5 * std::cos(here.heading), here.y -= 3.5 * std::sin(here.heading); // not far in
    w.emergency.trapped.push_back(k);
    ++w.emergency.stats.trapped;
}

/// Nobody can treat this person yet.
bool Simulation::held(Id patient) const {
    for (const auto& s : w.society.supports)
        if (s.patient == patient) return true; // they are being brought out
    for (auto k = w.emergency.trapped.rbegin(); k != w.emergency.trapped.rend(); ++k)
        if (k->patient == patient) {
            if (!k->freed) return true;
            for (auto later = w.emergency.trapped.rbegin(); later != k; ++later)
                if (later->by == k->by) return false; // they carry somebody else by now
            return std::any_of(w.society.beats.begin(), w.society.beats.end(),
                               [&](const Beat& b) { return b.person == k->by && b.chore == Chore::Carry; });
        }
    return false;
}

void Simulation::setFree(Trapped& k, Id person) {
    k.freed = w.now, k.by = person;
    ++w.emergency.stats.freed;
    Patient& p = at(w.society.patients, k.patient);
    if (p.stage == CareStage::Over) return;
    Place& them = p.officer != kNone ? at(w.people, p.officer).body.at : at(w.civilians, p.civilian).body.at;
    if (k.kind == TrapKind::Vehicle) {
        const Place car = at(w.vehicles, k.vehicle).place;
        if (car.kind == PlaceKind::Point || car.kind == PlaceKind::Space) {
            double x, y, h;
            placePosition(car, x, y, h);
            const Point2 clear = beside({PlaceKind::Point, nodeOf(car), x, y, h}, h - 1.5707963, 3.2);
            them = {PlaceKind::Point, nodeOf(car), clear.x, clear.y, h};
        } else {
            them = {PlaceKind::Point, nodeOf(them), 0, 0, 0};
            double h;
            vehiclePosition(at(w.vehicles, k.vehicle), them.x, them.y, h);
        }
    } else if (k.building != kNone) {
        them = doorstep(k.building, 0.6);
    }
    if (ControlledScene* s = controlled(k.incident))
        noteScene(*s, (person == kNone ? std::string("Somebody") : at(w.people, person).name) + " frees a person trapped " +
                          kTrapNames[idx(k.kind)]);
}

/// Every twenty seconds of a fire: what the hoses achieve against what still burns.
void Simulation::fireStep(Id incident) {
    ControlledScene& s = *controlled(incident);
    Rng& r = w.emergency.rng;
    double power = 0;
    std::vector<Id> engines;
    for (Id u : crewsAt(s))
        if (does(at(w.units, u), Capability::Fire)) engines.push_back(u);
    for (const auto& b : w.society.beats)
        if (b.chore == Chore::Hose && b.there && at(w.units, b.unit).incident == incident) {
            power += 0.5 + at(w.people, b.person).skill;
            for (const auto& t : s.tasks)
                if (t.kind == TaskKind::Hose && t.person == b.person) at(s.items, t.item).there = true; // rolled out on the way
        }
    constexpr double step = 1.0 / 3; // minutes
    if (s.heat > kEmbers) {
        s.heat = clamp01(s.heat + step * (0.010 * s.heat * (1 - 0.6 * s.heat) - 0.021 * power));
        s.peak = std::max(s.peak, s.heat);
        if (power > 0) chargeScene(s, 2.5 * power * step);
        if (s.heat > 0.6 && power < 1.5 && s.building != kNone && r.chance(0.02)) // the fire eats on
            addDamage(TargetKind::Building, s.building, 0.12 * s.heat, incident, DamageCause::Fire);
        if (s.heat <= kEmbers) {
            s.heat = 0;
            s.since = w.now;
            noteScene(s, "The fire is out");
            for (auto& t : s.tasks) t.done |= t.kind == TaskKind::Hose;
        }
    } else if (s.peak > 0.3 && s.heat == 0 && s.stage < SceneStage::Clearing && w.now - s.since < 40 * kMinute &&
               r.chance(0.0025 * s.peak * s.peak)) {
        s.heat = 0.16;
        ++w.emergency.stats.flareUps;
        noteScene(s, "The fire flares up again");
        if (engines.empty()) sendToScene(s, Capability::Fire);
        for (auto& t : s.tasks)
            if (t.kind == TaskKind::Hose) t.done = false, t.person = kNone;
    }
    if (s.building == kNone) return;
    // Two lines for every engine, and a pair that goes inside while anybody may be left there.
    int hoses = 0, searches = 0;
    for (const auto& t : s.tasks) hoses += t.kind == TaskKind::Hose, searches += t.kind == TaskKind::Search && !t.done;
    const Building& b = at(w.buildings, s.building);
    for (size_t k = static_cast<size_t>(hoses) / 2; s.heat > kEmbers && k < engines.size() && k < 3; ++k) {
        double ex, ey, eh;
        vehiclePosition(at(w.vehicles, at(w.units, engines[k]).vehicle), ex, ey, eh);
        for (const double aside : {-3.0 - 3.5 * static_cast<double>(k), 3.0 + 3.5 * static_cast<double>(k)}) {
            Place at_ = doorstep(s.building, aside * std::min(1.0, 0.5 + b.width / 40));
            at_.x += 5.5 * std::cos(at_.heading), at_.y += 5.5 * std::sin(at_.heading);
            const Point2 clear = clearOfCars(at_.x, at_.y) ? Point2{at_.x, at_.y} : beside(at_, at_.heading, 2);
            SceneItem line;
            line.kind = ItemKind::Hose, line.x = ex, line.y = ey, line.toX = clear.x, line.toY = clear.y;
            line.heading = at_.heading + 3.14159265358979;
            SceneTask t;
            t.kind = TaskKind::Hose, t.item = sizeOf(s.items);
            t.x = clear.x, t.y = clear.y, t.heading = line.heading, t.seconds = 150;
            s.items.push_back(line), s.tasks.push_back(t);
        }
    }
    bool missing = false;
    for (const auto& k : w.emergency.trapped) missing |= k.incident == incident && !k.freed && k.building == s.building;
    int inside = 0;
    for (const auto& c : w.civilians) inside += c.inside == s.building && atLarge(c);
    int looked = 0;
    for (const auto& t : s.tasks) looked += t.kind == TaskKind::Search && t.done;
    if (!engines.empty() && !searches && (missing || inside || looked < 1) && looked < 12) {
        const Place door = doorstep(s.building);
        for (const double aside : {-0.5, 0.5}) {
            SceneTask t;
            t.kind = TaskKind::Search, t.x = door.x - aside * std::sin(door.heading),
            t.y = door.y + aside * std::cos(door.heading);
            t.heading = door.heading + 3.14159265358979;
            t.seconds = r.between(70, 170);
            s.tasks.push_back(t);
        }
    }
}

/// People who are trapped anywhere at a scene: there is always work for two on each of them.
void Simulation::rescueStep(Id incident) {
    Rng& r = w.emergency.rng;
    ControlledScene& s = *controlled(incident);
    bool lost = false;
    for (Id n = 0; n < sizeOf(w.emergency.trapped); ++n) {
        Trapped& k = at(w.emergency.trapped, n);
        if (k.incident != incident || k.freed) continue;
        const Patient& p = at(w.society.patients, k.patient);
        if (p.stage == CareStage::Over) { // too late
            k.freed = w.now;
            for (auto& t : s.tasks)
                if (t.kind == TaskKind::Free && t.item == n) t.done = true;
            continue;
        }
        if (w.now - k.t > kTooLong) {
            setFree(k, kNone);
            continue;
        }
        if (!k.found) {
            lost |= k.kind != TrapKind::Smoke;
            continue;
        }
        if (k.kind == TrapKind::Smoke) continue; // carried out by whoever finds them
        int working = 0;
        for (const auto& t : s.tasks) working += t.kind == TaskKind::Free && t.item == n && !t.done;
        for (; working < 2; ++working) {
            SceneTask t;
            t.kind = TaskKind::Free, t.item = n;
            Place at_ = {PlaceKind::Point, kNone, s.x, s.y, s.heading};
            double angle = r.range(0, 6.28);
            if (k.kind == TrapKind::Vehicle) {
                double h;
                vehiclePosition(at(w.vehicles, k.vehicle), at_.x, at_.y, h);
                angle = h + (working ? 1.5707963 : -1.5707963);
            } else if (k.building != kNone) {
                at_ = doorstep(k.building, working ? 2.2 : -1.4);
                angle = at_.heading;
            }
            const Point2 where = beside(at_, angle, k.kind == TrapKind::Vehicle ? 1.5 : 0.8);
            t.x = where.x, t.y = where.y, t.heading = std::atan2(at_.y - where.y, at_.x - where.x);
            t.seconds = static_cast<int>(kRescueSlice);
            s.tasks.push_back(t);
        }
    }
    if (!lost) return;
    int looking = 0;
    for (const auto& t : s.tasks) looking += t.kind == TaskKind::Search && !t.done;
    for (; looking < 3; ++looking) { // over the rubble, or through the halls
        SceneTask t;
        t.kind = TaskKind::Search;
        const double half = s.building != kNone ? 0.45 * at(w.buildings, s.building).width : 8;
        Place at_ =
            s.building != kNone ? doorstep(s.building, r.range(-half, half)) : Place{PlaceKind::Point, kNone, s.x, s.y, 0};
        const Point2 where = beside(at_, at_.heading, 0.6);
        t.x = where.x, t.y = where.y, t.heading = at_.heading + 3.14159265358979, t.seconds = r.between(60, 150);
        s.tasks.push_back(t);
    }
}

void Simulation::rescueDone(Beat& b, size_t task) {
    const Id incident = at(w.units, b.unit).incident;
    Rng& r = w.emergency.rng;
    const Person& p = at(w.people, b.person);
    ControlledScene* s = controlled(incident);
    SceneTask& t = at(s->tasks, static_cast<Id>(task));
    if (t.kind == TaskKind::Hose) {
        at(s->items, t.item).there = true;
        t.done = s->heat <= kEmbers;
        return;
    }
    if (t.kind == TaskKind::Free) {
        Trapped& k = at(w.emergency.trapped, t.item);
        if (k.freed) {
            t.done = true;
            return;
        }
        const Unit& u = at(w.units, b.unit);
        const bool tools = at(w.vehicles, u.vehicle).kind == VehicleKind::RescueTruck;
        k.work -= kRescueSlice * (0.6 + 0.6 * p.skill) * (tools ? 1.7 : 1);
        if (k.work > 0) return; // the same task again
        const Id n = t.item;
        setFree(k, b.person);
        for (auto& o : s->tasks)
            if (o.kind == TaskKind::Free && o.item == n) o.done = true;
        return;
    }
    // A search of a building, a hall or a heap of rubble.
    t.done = true;
    const bool smoke = s->kind == SceneKind::Fire;
    for (auto& k : w.emergency.trapped) {
        if (k.incident != incident || k.found || k.freed) continue;
        if (!r.chance(clamp01((smoke ? 0.5 : 0.28) + 0.35 * p.skill - (smoke ? 0.3 * s->heat : 0)))) continue;
        k.found = w.now;
        noteScene(*s, p.name + " finds a person trapped " + kTrapNames[idx(k.kind)]);
        if (k.kind != TrapKind::Smoke) break;
        setFree(k, b.person);
        // Out of the door and across the street with them.
        const Place away = musterPoint(s->building);
        b.chore = Chore::Carry, b.goal = away, b.there = false, b.lasts = 5;
        b.goal.heading += 3.14159265358979;
        break;
    }
    // Smoke can take those who came to help as well.
    if (smoke && s->heat > 0.5 && b.chore != Chore::Carry && r.chance(0.035 * s->heat * (1.3 - p.skill))) {
        const double harm = r.range(0.25, 0.6);
        const Id officer = b.person, building = s->building;
        const std::string name = p.name;
        noteScene(*s, name + " does not come out again");
        const size_t before = w.society.patients.size();
        officerDown(officer, harm, incident); // may create an incident, so nothing from above is valid any more
        if (w.society.patients.size() > before) {
            trap(w.society.patients.back().id, incident, TrapKind::Smoke, kNone, building, 60);
        }
    }
}

/// Whoever is carried stays with the one who carries.
void Simulation::carried(const Beat& b) {
    const Place& me = at(w.people, b.person).body.at;
    for (const auto& s : w.society.supports) {
        if (s.patient == kNone || s.carrier != b.person) continue;
        const Patient& p = at(w.society.patients, s.patient);
        if (p.stage != CareStage::Waiting) return;
        Place& them = p.officer != kNone ? at(w.people, p.officer).body.at : at(w.civilians, p.civilian).body.at;
        them.x = me.x + 0.7 * std::cos(me.heading), them.y = me.y + 0.7 * std::sin(me.heading), them.heading = me.heading;
        them.id = me.id;
        return;
    }
    for (auto k = w.emergency.trapped.rbegin(); k != w.emergency.trapped.rend(); ++k) {
        if (k->by != b.person || !k->freed) continue;
        const Patient& p = at(w.society.patients, k->patient);
        if (p.stage != CareStage::Waiting) return;
        Place& them = p.officer != kNone ? at(w.people, p.officer).body.at : at(w.civilians, p.civilian).body.at;
        them.x = me.x + 0.7 * std::cos(me.heading), them.y = me.y + 0.7 * std::sin(me.heading), them.heading = me.heading;
        them.id = me.id;
        return;
    }
}

/// What a new incident of these kinds does to the people who are there at that moment.
void Simulation::emergencyArises(Id incident) {
    if (!w.society.enabled) return;
    Rng& r = w.emergency.rng;
    const std::string key = def(at(w.incidents, incident)).key;
    const double severity = at(w.incidents, incident).severity;
    const Id building = at(w.incidents, incident).building;
    // Crews drive up to the house itself, not only to the nearest junction.
    if ((key == "building_collapse" || key == "industrial_accident" || key == "fire") && building != kNone && !spotOf(incident))
        w.society.spots.push_back({incident, doorstep(building, 1)});
    if ((key == "building_collapse" || key == "industrial_accident") && building != kNone) {
        const bool collapse = key == "building_collapse";
        std::vector<Id> inside, others;
        for (const auto& c : w.civilians) {
            if (!atLarge(c) || inContact(c.id)) continue;
            if (c.inside == building)
                inside.push_back(c.id);
            else if (idle(c) && (c.home == building || c.work == building ||
                                 at(w.buildings, c.home).district == at(w.incidents, incident).district))
                others.push_back(c.id);
        }
        // The city stands for many more people than those who are characters: somebody who lives nearby was visiting.
        const int wanted = 1 + static_cast<int>(3 * severity * r.uniform());
        while (sizeOf(inside) < wanted && !others.empty()) {
            const Id k = r.index(sizeOf(others));
            Civilian& c = at(w.civilians, at(others, k));
            stepOut(c, doorstep(building));
            inside.push_back(c.id);
            others.erase(others.begin() + k);
        }
        int hurt = 0;
        for (Id c : inside) {
            const double u = r.uniform(), v = r.uniform();
            if (hurt && u > 0.35 + 0.6 * severity) {
                goHome(c); // got out in time
                continue;
            }
            ++hurt;
            const Id p = newPatient(c, 0.2 + 0.55 * severity * v, incident);
            trap(p, incident, collapse ? TrapKind::Rubble : TrapKind::Machine, kNone, building,
                 r.range(400, 900) + 2400 * severity * v);
        }
    }
    if (key == "flooding" && at(w.incidents, incident).edge != kNone) {
        const Id edge = at(w.incidents, incident).edge;
        std::vector<Id> near;
        const RoadSpot mid = streetSpot(edge, at(w.edges, edge).length / 2, 0);
        for (const auto& c : w.civilians) {
            if (!idle(c) || c.inside == kNone) continue;
            const Building& b = at(w.buildings, c.inside);
            if (std::hypot(b.x - mid.x, b.y - mid.y) < 220) near.push_back(c.id);
        }
        const int wanted = std::min(sizeOf(near), 1 + static_cast<int>(2 * severity));
        for (int n = 0; n < wanted; ++n) {
            const Id k = r.index(sizeOf(near));
            const Id who = at(near, k), house = at(w.civilians, who).inside;
            near.erase(near.begin() + k);
            const double u = r.uniform();
            trap(newPatient(who, 0.1 + 0.3 * severity * u, incident), incident, TrapKind::Water, kNone, house, r.range(240, 700));
        }
    }
}

} // namespace metro
