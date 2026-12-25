// SPDX-License-Identifier: Apache-2.0
// Civilians follow daily routines and react to incidents they can perceive.
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
double homeWeight(const Building& b) {
    return b.kind == BuildingKind::House ? 1.0 : b.kind == BuildingKind::Apartment ? 1.0 + b.floors : 0.0;
}
double jobWeight(const Building& b) {
    switch (b.kind) {
    case BuildingKind::House:
    case BuildingKind::Apartment:
        return 0;
    case BuildingKind::Office:
        return 1.0 + b.floors;
    case BuildingKind::Hospital:
        return 8;
    case BuildingKind::Shop:
        return 1.5;
    default:
        return 2.5;
    }
}
/// Draws an index from cumulative weights.
Id draw(const std::vector<double>& cumulative, Rng& r) {
    const double u = r.uniform() * cumulative.back();
    return static_cast<Id>(std::min(std::upper_bound(cumulative.begin(), cumulative.end(), u) - cumulative.begin(),
                                    static_cast<std::ptrdiff_t>(cumulative.size()) - 1));
}
} // namespace

std::string Simulation::makeName(Rng& r) {
    static constexpr const char* first[] = {"Adaeze", "Amir",   "Anneke", "Aria",   "Bao",    "Beatriz", "Callum", "Camille",
                                            "Dario",  "Devika", "Eero",   "Elena",  "Farid",  "Fiona",   "Gareth", "Hana",
                                            "Idris",  "Ines",   "Jonas",  "Kavya",  "Kofi",   "Leila",   "Luca",   "Maren",
                                            "Mateo",  "Mei",    "Nadia",  "Noor",   "Oskar",  "Petra",   "Quinn",  "Rafael",
                                            "Ravi",   "Renata", "Samir",  "Sigrid", "Tamsin", "Tomas",   "Yara",   "Zofia"};
    static constexpr const char* last[] = {
        "Abara",    "Albrecht",  "Arslan",    "Bellamy",  "Castellan",    "Chaudry",  "Darrow", "Desrosiers",
        "Eklund",   "Farrow",    "Galloway",  "Haddad",   "Halvorsen",    "Ibarra",   "Jansen", "Kaminski",
        "Kessler",  "Lachance",  "Lindqvist", "Mbeki",    "Moreau",       "Nakagawa", "Novak",  "Okafor",
        "Oyelaran", "Pelletier", "Quintero",  "Rahimi",   "Rosewood",     "Santoro",  "Sandhu", "Tremaine",
        "Ueda",     "Vance",     "Vasquez",   "Whitlock", "Winterbourne", "Yilmaz",   "Zhang",  "Zielinski"};
    const int f = r.index(static_cast<int>(std::size(first)));
    return std::string(first[f]) + " " + last[r.index(static_cast<int>(std::size(last)))];
}

void Simulation::createCivilians() {
    Rng& r = rng(Stream::Population);
    std::vector<double> homes, jobs;
    double h = 0, j = 0;
    for (const auto& b : w.buildings) {
        const DistrictDef& d = at(w.scenario.districts, b.district);
        homes.push_back(h += homeWeight(b) * d.residentShare);
        jobs.push_back(j += jobWeight(b) * d.jobShare);
    }
    if (h <= 0 || j <= 0) return;
    w.civilians.reserve(static_cast<size_t>(w.scenario.civilians));
    for (int i = 0; i < w.scenario.civilians; ++i) {
        Civilian c;
        c.id = i;
        c.home = draw(homes, r);
        c.work = r.chance(0.68) ? draw(jobs, r) : kNone;
        c.node = at(w.buildings, c.home).node;
        c.workMinute = r.chance(0.12) ? r.between(0, 1439) : static_cast<int>(std::clamp(r.normal(510, 50), 300.0, 780.0));
        c.bravery = clamp01(r.normal(0.45, 0.18));
        c.empathy = clamp01(r.normal(0.55, 0.18));
        c.trust = clamp01(r.normal(0.6, 0.15));
        w.civilians.push_back(c);
        civilianEnter(w.civilians.back(), c.home);
        // Start the first journey in time for work, or at a random daytime minute.
        const int minute = c.work != kNone ? c.workMinute - r.between(15, 45) : r.between(540, 1200);
        planCivilian(i, std::max(0, minute) * kMinute);
    }
}

void Simulation::civilianEnter(Civilian& c, Id building) {
    civilianLeave(c);
    c.inside = building;
    ++at(w.buildings, building).occupants;
}
void Simulation::civilianLeave(Civilian& c) {
    if (c.inside != kNone) --at(w.buildings, c.inside).occupants;
    c.inside = kNone;
}

void Simulation::civilianTravel(Civilian& c, Id building, CivilianState then) {
    Rng& r = rng(Stream::Population);
    const Node& a = at(w.nodes, c.node);
    const Building& b = at(w.buildings, building);
    const double metres = std::abs(a.x - b.x) + std::abs(a.y - b.y);
    c.mode = metres < 450 || (metres < 1100 && r.chance(0.5)) ? TravelMode::Walk
             : r.chance(0.28)                                 ? TravelMode::Transit
                                                              : TravelMode::Drive;
    c.destination = building;
    c.destinationState = then;
    c.state = CivilianState::Travelling;
    ++c.trips;
    ++at(w.tripsByMode, static_cast<Id>(c.mode));
    civilianLeave(c);
    // Transit riders travel at bus speed including the wait; the buses themselves are separate vehicles.
    const Id id = c.id;
    const Id mover =
        startMover(MoverKind::Civilian, id, c.node, b.node, c.mode, c.mode == TravelMode::Transit ? 0.55 : 1.0, false, false);
    at(w.civilians, id).mover = mover;
}

void Simulation::civilianArrived(Id id) {
    Civilian& c = at(w.civilians, id);
    Rng& r = rng(Stream::Population);
    c.state = c.destinationState;
    civilianEnter(c, c.destination);
    SimTime stay;
    switch (c.state) {
    case CivilianState::Working:
        stay = static_cast<SimTime>(r.range(7.2, 9.0) * kHour);
        break;
    case CivilianState::Leisure:
        stay = r.between(35, 150) * kMinute;
        if (at(w.buildings, c.destination).kind == BuildingKind::Shop)
            at(w.districts, at(w.buildings, c.destination).district).commerce += 1;
        break;
    default: { // home until the next working day or the next errand
        const SimTime day = w.now - w.now % kDay;
        if (c.work != kNone) {
            SimTime next = day + (c.workMinute - r.between(15, 45)) * kMinute;
            while (next <= w.now + 5 * kHour) next += kDay;
            const bool weekend = (next / kDay) % 7 >= 5;
            if (weekend && r.chance(0.75))
                next = std::max(w.now + 5 * kHour, next - next % kDay + r.between(600, 1200) * kMinute);
            stay = next - w.now;
        } else {
            const SimTime next = day + kDay + r.between(540, 1200) * kMinute;
            stay = w.now % kDay < 15 * kHour && r.chance(0.45) ? r.between(60, 240) * kMinute : next - w.now;
        }
    }
    }
    planCivilian(id, stay);
}

void Simulation::planCivilian(Id id, SimTime delay) {
    schedule(w.now + delay, EventType::CivilianNext, id, ++at(w.civilians, id).chain);
}

void Simulation::civilianNext(Id id, int chain) {
    Civilian& c = at(w.civilians, id);
    if (c.chain != chain || c.state == CivilianState::Hospital || c.state == CivilianState::Travelling) return;
    Rng& r = rng(Stream::Population);
    if (c.state != CivilianState::Home) {
        // After work some people go out first; everybody else goes home.
        if (c.state == CivilianState::Working && r.chance(0.35)) {
            const auto& local = at(w.districts, at(w.nodes, c.node).district).buildings;
            for (int k = 0; k < 6; ++k) {
                const Id b = at(local, r.index(sizeOf(local)));
                if (at(w.buildings, b).kind == BuildingKind::Shop && at(w.buildings, b).condition > 0.4)
                    return civilianTravel(c, b, CivilianState::Leisure);
            }
        }
        return civilianTravel(c, c.home, CivilianState::Home);
    }
    const SimTime day = w.now / kDay;
    if (c.work != kNone && day % 7 < 5) {
        if (at(w.buildings, c.work).condition > 0.35) return civilianTravel(c, c.work, CivilianState::Working);
        planCivilian(id, kDay); // workplace unusable: stay at home today
        return;
    }
    const auto& pool = w.buildings;
    for (int k = 0; k < 12; ++k) {
        const Building& b = at(pool, r.index(sizeOf(pool)));
        if (b.kind == BuildingKind::Shop && b.condition > 0.4) return civilianTravel(c, b.id, CivilianState::Leisure);
    }
    planCivilian(id, 6 * kHour);
}

void Simulation::injureCivilians(Incident& inc, int count) {
    // The people hurt are those closest to the scene who are not already in hospital.
    const Node& n = at(w.nodes, inc.node);
    std::vector<std::pair<double, Id>> near;
    for (const auto& c : w.civilians) {
        if (c.state == CivilianState::Hospital) continue;
        const Id at_ = c.mover != kNone ? at(w.movers, c.mover).node : c.node;
        const double d = std::hypot(at(w.nodes, at_).x - n.x, at(w.nodes, at_).y - n.y);
        near.push_back({d, c.id});
    }
    const size_t k = std::min(near.size(), static_cast<size_t>(std::max(0, count)));
    std::partial_sort(near.begin(), near.begin() + static_cast<std::ptrdiff_t>(k), near.end());
    Rng& r = rng(Stream::Population);
    for (size_t i = 0; i < k; ++i) {
        Civilian& c = at(w.civilians, near[i].second);
        stopMover(c.mover);
        c.mover = kNone;
        civilianLeave(c);
        c.state = CivilianState::Hospital;
        ++c.chain;
        ++c.injuries;
        const double shortest = r.range(0.3, 2);
        const double days = shortest + r.uniform() * inc.severity * 12;
        schedule(w.now + static_cast<SimTime>(days * kDay), EventType::CivilianRecovered, c.id);
    }
    inc.casualties += count;
    w.today.casualties += count;
}

void Simulation::civilianRecovered(Id id) {
    Civilian& c = at(w.civilians, id);
    if (c.state != CivilianState::Hospital) return;
    c.node = at(w.buildings, c.home).node;
    c.destination = c.home;
    c.destinationState = CivilianState::Home;
    civilianArrived(id);
}

void Simulation::reactToIncident(Incident& inc) {
    const IncidentTypeDef& t = def(inc);
    const Node n = at(w.nodes, inc.node);
    const double radius = 180 + 260 * inc.severity;
    const double threat = t.lawful ? 0.05
                                   : inc.severity * (t.needs.empty()                      ? 0.5
                                                     : t.needs[0].capability == "medical" ? 0.25
                                                                                          : 1.0);
    int helpers = 0, reporters = 0;
    for (auto& c : w.civilians) {
        if (c.state != CivilianState::Travelling || c.mover == kNone) continue;
        Mover& m = at(w.movers, c.mover);
        double x, y, heading;
        moverPosition(m, x, y, heading);
        if (std::abs(x - n.x) > radius || std::abs(y - n.y) > radius) continue;
        // Each reaction has a utility built from the person's traits; the highest one wins.
        const double flee = threat * (1.4 - c.bravery), help = c.empathy * c.bravery * (1.2 - threat) * inc.severity * 1.6;
        const double report = c.trust * (0.35 + 0.5 * inc.severity) * (t.lawful ? 0.1 : 1), observe = 0.28 * (1 - threat),
                     avoid = 0.22 + 0.4 * threat;
        const double best = std::max({flee, help, report, observe, avoid});
        c.reaction = best == flee      ? Reaction::Flee
                     : best == help    ? Reaction::Help
                     : best == report  ? Reaction::Report
                     : best == observe ? Reaction::Observe
                                       : Reaction::Avoid;
        c.reactionUntil = w.now + 10 * kMinute;
        helpers += c.reaction == Reaction::Help;
        reporters += c.reaction == Reaction::Report;
        if ((c.reaction == Reaction::Flee || c.reaction == Reaction::Avoid) && !m.path.empty() && inc.edge != kNone) {
            // Turn away at the next junction if the planned route passes the scene.
            for (size_t k = static_cast<size_t>(m.step) + 1; k < m.path.size(); ++k) {
                if (m.path[k] != inc.edge) continue;
                ++at(w.edges, inc.edge).closures;
                const Edge& e = at(w.edges, at(m.path, m.step));
                std::vector<Id> detour = findPath(e.from == m.node ? e.to : e.from, m.target, false, false);
                --at(w.edges, inc.edge).closures;
                if (!detour.empty()) {
                    m.path.resize(static_cast<size_t>(m.step) + 1);
                    m.path.insert(m.path.end(), detour.begin(), detour.end());
                    ++w.reroutes;
                }
                break;
            }
        }
    }
    if (helpers) inc.severity = std::max(0.05, inc.severity - std::min(0.08, 0.02 * helpers));
    if (reporters && inc.status == IncidentStatus::Undetected) inc.reported = std::min(inc.reported, w.now + kMinute);
}

} // namespace metro
