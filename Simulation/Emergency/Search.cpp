// SPDX-License-Identifier: Apache-2.0
// Somebody is missing. The crews divide the streets around the place where the person was last seen, go through them one by one,
// follow what they hear and may find nobody. They never know more than what somebody has seen or told them.
#include "Institutions/Fleet.h"
#include "World/Identity.h"
#include "World/Simulation.h"
#include "World/Street.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr SimTime kSearchStep = 30;
constexpr double kChildPace = 0.9;
constexpr int kMostSectors = 16;
int searchKind(const std::string& key) {
    return key == "missing_person" ? 0 : key == "lost_hiker" ? 1 : key == "missing_child" ? 2 : -1;
}
} // namespace

SearchEffort* Simulation::searchFor(Id incident) {
    for (auto s = w.emergency.searches.rbegin(); s != w.emergency.searches.rend(); ++s)
        if (s->incident == incident) return &*s;
    return nullptr;
}
const SearchEffort* Simulation::searchFor(Id incident) const { return const_cast<Simulation*>(this)->searchFor(incident); }

/// Somebody goes missing: long before anybody calls. True when this kind of incident is about that.
bool Simulation::goesMissing(Id incident) {
    const int kind = searchKind(def(at(w.incidents, incident)).key);
    if (!w.society.enabled || kind < 0) return false;
    Rng& r = w.emergency.rng;
    const District& d = at(w.districts, at(w.incidents, incident).district);
    SearchEffort s;
    s.incident = incident, s.kind = static_cast<SearchKind>(kind);
    s.lost = s.t = w.now;
    s.civilian = fallsIll(at(w.incidents, incident).district); // more often somebody old or unwell
    if (s.civilian == kNone) return true;
    const Place home = doorstep(at(w.civilians, s.civilian).home);
    Place from = home, goal = home;
    const auto away = [&](const Place& p, double least, double most) { // somewhere outside a building within that distance
        std::vector<Id> found;
        for (Id b : d.buildings)
            if (const double m = std::hypot(at(w.buildings, b).x - p.x, at(w.buildings, b).y - p.y); m > least && m < most)
                found.push_back(b);
        return found.empty() ? p : doorstep(at(found, r.index(sizeOf(found))), 2);
    };
    if (s.kind == SearchKind::Missing) {
        const bool far = r.chance(0.15); // further than anybody would think
        goal = far ? away(home, 1300, 6000) : away(home, 250, 1300);
    } else if (s.kind == SearchKind::Child) {
        goal = away(home, 90, 550);
        s.child = makeName(r);
        s.childX = home.x, s.childY = home.y, s.goalX = goal.x, s.goalY = goal.y;
    } else { // out where the houses end: into the open country beside a road
        std::vector<std::pair<double, Id>> roads;
        for (Id e = 0; e < sizeOf(w.edges); ++e) {
            const Edge& k = at(w.edges, e);
            if (k.kind == RoadKind::Water || k.kind == RoadKind::Bridge || k.kind == RoadKind::Tunnel || k.length < 90) continue;
            const RoadSpot mid = streetSpot(e, k.length / 2, 0);
            double nearest = 1e9;
            for (const auto& b : w.buildings) nearest = std::min(nearest, std::hypot(b.x - mid.x, b.y - mid.y));
            roads.push_back({-nearest + 0.05 * std::hypot(mid.x - home.x, mid.y - home.y), e});
        }
        std::sort(roads.begin(), roads.end());
        if (roads.empty()) return true;
        const Id edge = at(roads, r.index(std::min(12, sizeOf(roads)))).second;
        const Edge& e = at(w.edges, edge);
        const double along = r.range(0.25, 0.75) * e.length, side = r.uniform() < 0.5 ? -1 : 1, off = r.range(26, 85);
        const RoadSpot p = streetSpot(edge, along, side * off), start = streetSpot(edge, 0.1 * e.length, side * 9);
        goal = {PlaceKind::Point, e.from, p.x, p.y, p.heading};
        from = {PlaceKind::Point, e.from, start.x, start.y, start.heading};
    }
    s.plain = r.uniform() < 0.3 ? 0.02 : r.range(0.4, 1);
    s.x = from.x, s.y = from.y;
    Incident& inc = at(w.incidents, incident);
    inc.node = from.id;
    double least = 1e18;
    for (Id e : at(w.nodes, from.id).edges)
        if (const double f = roadFoot(w, at(w.edges, e), from.x, from.y).away; f < least) least = f, inc.edge = e;
    w.society.spots.push_back({incident, from});
    if (s.kind != SearchKind::Child) {
        // On foot; whoever goes for a walk in the country has got there by some means that nobody noticed.
        Civilian& c = at(w.civilians, s.civilian);
        stepOut(c, from);
        Character& p = soul(s.civilian);
        p.errand = Errand::Missing, p.task = incident;
        c.mode = TravelMode::Walk;
        c.state = CivilianState::Travelling, c.destinationState = CivilianState::Errand;
        ++c.trips;
        ++at(w.tripsByMode, static_cast<Id>(c.mode));
        journey(MoverKind::Civilian, s.civilian, goal, c.mode);
    }
    w.emergency.searches.push_back(std::move(s));
    return true;
}

/// The position of whoever is missed, or false when they are out of everybody's sight.
bool Simulation::missingAt(const SearchEffort& s, double& x, double& y) const {
    if (s.kind == SearchKind::Child) {
        x = s.childX, y = s.childY;
        return true;
    }
    const Civilian& c = at(w.civilians, s.civilian);
    const Character& who = at(w.society.people, s.civilian);
    if (who.errand != Errand::Missing || who.task != s.incident) return false;
    double h;
    bodyPosition(c.body, x, y, h);
    return c.inside == kNone;
}

/// The call has come in: which streets come first?
void Simulation::searchBegins(Id incident) {
    SearchEffort* s = searchFor(incident);
    if (!s || !s->sectors.empty()) return;
    s->t = w.now;
    s->reach = s->kind == SearchKind::Child ? 420 : s->kind == SearchKind::Hiker ? 700 : 900;
    ++w.emergency.stats.searches;
    searchSectors(*s);
    schedule(w.now + kSearchStep, EventType::SearchStep, incident);
}

void Simulation::searchSectors(SearchEffort& s) {
    std::vector<std::pair<double, Id>> near;
    for (Id e = 0; e < sizeOf(w.edges); ++e) {
        if (at(w.edges, e).kind == RoadKind::Water || at(w.edges, e).length < 25) continue;
        const RoadSpot mid = streetSpot(e, at(w.edges, e).length / 2, 0);
        const double d = std::hypot(mid.x - s.x, mid.y - s.y);
        const bool known = std::any_of(s.sectors.begin(), s.sectors.end(), [&](const Sector& k) { return k.edge == e; });
        if (d < s.reach && !known) near.push_back({d, e});
    }
    std::sort(near.begin(), near.end());
    for (size_t k = 0; k < near.size() && k < kMostSectors; ++k) {
        Sector q;
        q.edge = near[k].second;
        q.weight = std::exp(-near[k].first / (0.6 * s.reach));
        s.sectors.push_back(q);
    }
}

/// What somebody says they have seen. Some of it is wrong, and the searchers cannot tell.
void Simulation::searchClue(SearchEffort& s) {
    Rng& r = w.emergency.rng;
    double x = 0, y = 0;
    const bool there = missingAt(s, x, y);
    const bool wrong = !there || r.chance(0.3);
    SearchClue c;
    c.t = w.now, c.wrong = wrong, c.sighting = r.chance(0.6);
    double least = 1e18;
    if (wrong) {
        c.edge = at(s.sectors, r.index(sizeOf(s.sectors))).edge;
    } else {
        for (Id e = 0; e < sizeOf(w.edges); ++e) {
            const RoadSpot mid = streetSpot(e, at(w.edges, e).length / 2, 0);
            if (std::hypot(mid.x - x, mid.y - y) > 700 || at(w.edges, e).kind == RoadKind::Water) continue;
            const double d = roadFoot(w, at(w.edges, e), x, y).away + r.range(0, 90);
            if (d < least) least = d, c.edge = e;
        }
        if (c.edge == kNone) return;
    }
    const std::string& street = at(w.edges, c.edge).name;
    c.text = c.sighting ? "Somebody was seen near " + street + " who fits the description"
                        : "Something that may belong to the missing person lies near " + street;
    if (std::none_of(s.sectors.begin(), s.sectors.end(), [&](const Sector& k) { return k.edge == c.edge; })) {
        Sector q;
        q.edge = c.edge;
        s.sectors.push_back(q);
    }
    const RoadSpot at_ = streetSpot(c.edge, at(w.edges, c.edge).length / 2, 0);
    for (auto& k : s.sectors) {
        const RoadSpot mid = streetSpot(k.edge, at(w.edges, k.edge).length / 2, 0);
        const double d = std::hypot(mid.x - at_.x, mid.y - at_.y);
        k.weight += (k.edge == c.edge ? 0.9 : 0.4) * std::exp(-d / 180);
    }
    s.clues.push_back(std::move(c));
}

/// As long as somebody is looked for, the incident is open.
bool Simulation::searchHolds(Incident& inc) const {
    const SearchEffort* s = searchFor(inc.id);
    if (!s || s->sectors.empty() || s->stage != SearchStage::Active) return false;
    for (double& left : inc.work) left = std::max(left, 20.0);
    return true;
}

void Simulation::searchStep(Id incident) {
    SearchEffort* found = searchFor(incident);
    if (!found) return;
    Rng& r = w.emergency.rng;
    if (found->stage == SearchStage::Suspended) { // days later
        const Id who = found->civilian;
        if (found->kind != SearchKind::Child && soul(who).errand == Errand::Missing && soul(who).task == incident) {
            const double u = r.uniform();
            if (u < 0.6)
                goHome(who);
            else
                newPatient(who, 0.3 + 0.5 * u, kNone); // a passer-by calls an ambulance
            searchFor(incident)->ended = w.now;
        }
        return;
    }
    if (found->stage != SearchStage::Active) return;
    SearchEffort& s = *found;
    const auto status = at(w.incidents, incident).status;
    if (status != IncidentStatus::Reported && status != IncidentStatus::OnScene) return;
    // Children wander on for a while.
    if (s.kind == SearchKind::Child && w.now - s.lost < 3 * kHour) {
        Place me{PlaceKind::Point, kNone, s.childX, s.childY, s.childHeading};
        stepToward(me, s.goalX, s.goalY, kChildPace * static_cast<double>(kSearchStep) * 0.15);
        s.childX = me.x, s.childY = me.y, s.childHeading = me.heading;
    }
    double x = 0, y = 0;
    const bool there = missingAt(s, x, y);
    const int hour = static_cast<int>(w.now % kDay / kHour);
    const bool dark = hour >= 21 || hour < 6;
    const double view = (dark ? 0.5 : 1) * (w.weather == Weather::Storm || w.weather == Weather::Snow ? 0.6 : 1);
    const std::vector<Id> units = at(w.incidents, incident).units;
    for (auto& k : s.sectors) // a crew that was called away leaves its street to others
        if (k.unit != kNone && !std::count(units.begin(), units.end(), k.unit)) k.unit = kNone, k.until = 0;
    for (Id id : units) {
        const Unit& u = at(w.units, id);
        if (u.status == UnitStatus::OnScene && w.now > u.shiftEnds + 20 * kMinute && !engaged(id)) { // the next shift goes on
            auto& all = at(w.incidents, incident).units;
            all.erase(std::remove(all.begin(), all.end(), id), all.end());
            for (auto& k : s.sectors)
                if (k.unit == id) k.unit = kNone, k.until = 0;
            releaseUnit(id);
            continue;
        }
        if (u.crew.empty() || does(u, Capability::Medical) || does(u, Capability::Command)) continue;
        s.unitMinutes += static_cast<double>(kSearchStep) / 60;
        const auto mine = std::find_if(s.sectors.begin(), s.sectors.end(), [&](const Sector& k) { return k.unit == id; });
        if (there) { // eyes
            double vx, vy, vh;
            vehiclePosition(at(w.vehicles, u.vehicle), vx, vy, vh);
            for (Id p : u.crew) {
                const Body& b = at(w.people, p).body;
                const bool foot = b.at.kind == PlaceKind::Point && u.status == UnitStatus::OnScene;
                const double px = foot ? b.at.x : vx, py = foot ? b.at.y : vy, d = std::hypot(px - x, py - y);
                if (d > (foot ? 60 : 30) * view || !inSight(px, py, x, y)) continue;
                if (!r.chance(s.plain * (foot ? 0.3 : 0.12) * (0.5 + 0.7 * at(w.people, p).skill))) continue;
                s.finder = p;
                return searchEnds(incident, SearchStage::Found);
            }
        }
        if (u.status != UnitStatus::OnScene || engaged(id)) continue;
        if (mine != s.sectors.end() && !mine->until) {
            mine->until = w.now + static_cast<SimTime>(std::min(16.0, 5 + at(w.edges, mine->edge).length / 45) * kMinute);
            continue;
        } else if (mine != s.sectors.end() && w.now < mine->until) {
            continue;
        }
        if (mine != s.sectors.end()) {
            mine->weight *= 1 - 0.7 * std::min(1.0, 260 / at(w.edges, mine->edge).length); // a long road takes several stops
            ++mine->passes;
            mine->unit = kNone, mine->until = 0;
        } else if (w.now - at(w.incidents, incident).arrived < 4 * kMinute) {
            continue; // first they hear the person who has called
        }
        double cx, cy, ch;
        vehiclePosition(at(w.vehicles, u.vehicle), cx, cy, ch);
        Sector* next = nullptr;
        double best = 0;
        for (auto& k : s.sectors) {
            if (k.unit != kNone || at(w.edges, k.edge).closures > 0) continue;
            const RoadSpot mid = streetSpot(k.edge, at(w.edges, k.edge).length / 2, 0);
            const double score = k.weight / (1 + std::hypot(mid.x - cx, mid.y - cy) / 700);
            if (score > best) best = score, next = &k;
        }
        if (!next) continue;
        next->unit = id;
        static constexpr double stops[] = {0.5, 0.25, 0.75, 0.12, 0.88, 0.38, 0.62};
        sector_ = next->edge, along_ = stops[next->passes % 7], quiet_ = true;
        sendUnit(id, at(w.edges, next->edge).from, UnitStatus::Responding);
        sector_ = kNone, quiet_ = false;
    }
    int looking = 0;
    double hope = 0;
    for (const auto& k : s.sectors) looking += k.until > 0, hope = std::max(hope, k.weight);
    if (looking && r.chance(0.011 * looking)) searchClue(s);
    if (hope < 0.12 && s.reach < 2500) s.reach *= 1.5, searchSectors(s);
    if (w.now - s.t > 90 * kMinute && r.chance(0.0006)) return searchEnds(incident, SearchStage::Returned);
    const SimTime limit = (s.kind == SearchKind::Child ? 12 : s.kind == SearchKind::Hiker ? 11 : 8) * kHour;
    if (w.now - s.t > limit) return searchEnds(incident, SearchStage::Suspended);
    schedule(w.now + kSearchStep, EventType::SearchStep, incident);
}

void Simulation::searchEnds(Id incident, SearchStage how) {
    {
        SearchEffort& s = *searchFor(incident);
        s.stage = how, s.ended = w.now;
        for (auto& k : s.sectors) k.unit = kNone, k.until = 0;
    }
    const SearchEffort s = *searchFor(incident);
    EmergencyStats& stats = w.emergency.stats;
    Rng& r = w.emergency.rng;
    const std::string name = s.kind == SearchKind::Child ? s.child : identityOf(at(w.civilians, s.civilian).body.look).name;
    const std::string where = at(w.districts, at(w.incidents, incident).district).name;
    std::string outcome;
    if (how == SearchStage::Found) {
        ++stats.found;
        // Hours in the open take their toll, more in bad weather.
        const double hours = static_cast<double>(w.now - s.lost) / kHour;
        const double toll =
            (s.kind == SearchKind::Hiker ? 0.045 : 0.018) * (w.weather == Weather::Storm || w.weather == Weather::Snow ? 2.2 : 1);
        const double harm = clamp01(hours * toll * r.range(0.5, 1.5));
        const Person& finder = at(w.people, s.finder);
        log(LogCategory::Incident, 1, finder.name + " finds " + name + ", who was missing in " + where + ".", finder.agency,
            incident);
        outcome = "ended when the missing person was found";
        if (s.kind != SearchKind::Child) {
            if (s.kind == SearchKind::Hiker ? harm > 0.05 : harm > 0.16)
                newPatient(s.civilian, std::max(0.15, harm), incident), outcome += " and handed to an ambulance crew";
            else
                goHome(s.civilian);
        }
    } else if (how == SearchStage::Returned) {
        ++stats.returned;
        outcome = "ended when the missing person came back alone";
        if (s.kind != SearchKind::Child) goHome(s.civilian);
    } else {
        ++stats.suspended;
        outcome = "was suspended without a result";
        schedule(w.now + r.between(10, 70) * kHour, EventType::SearchStep, incident);
    }
    closeIncident(at(w.incidents, incident), how == SearchStage::Suspended ? IncidentStatus::Expired : IncidentStatus::Resolved,
                  outcome);
}

} // namespace metro
