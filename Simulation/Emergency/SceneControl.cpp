// SPDX-License-Identifier: Apache-2.0
// What happens around an incident: crews close off a place, keep people out of it, examine what lies there and take everything
// away again when they have finished. Each service does its own part under its own leader. Nobody outside gives these orders.
#include "Institutions/Fleet.h"
#include "World/Simulation.h"
#include "World/Street.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr double kAtHand = 4.6; ///< metres to a task from which it is done: a vehicle may stand on the spot
constexpr SimTime kSceneStep = 20;
constexpr SimTime kPatrolExamines = 30 * kMinute;  ///< without specialists the first crew does what it can
constexpr SimTime kLongestExamination = 4 * kHour; ///< what has not been found by then never is
constexpr SimTime kGivesUp = 10 * kMinute;         ///< on the way to a spot that nobody can get to
constexpr SimTime kNobodyComes = 50 * kMinute;
constexpr SimTime kFireWatch = 20 * kMinute;
constexpr double kTapeNear = 0.3, kTapeFar = 3.2; ///< metres from the kerb

Chore choreOf(TaskKind k) {
    switch (k) {
    case TaskKind::Place:
    case TaskKind::Collect:
        return Chore::Set;
    case TaskKind::Examine:
        return Chore::Examine;
    case TaskKind::Record:
        return Chore::Record;
    case TaskKind::Guard:
        return Chore::Guard;
    case TaskKind::Hose:
        return Chore::Hose;
    case TaskKind::Search:
        return Chore::Inside;
    default:
        return Chore::Free;
    }
}
/// Work with barriers and findings, which can as well be done from a step further away.
bool onGround(TaskKind k) {
    return k == TaskKind::Place || k == TaskKind::Collect || k == TaskKind::Examine || k == TaskKind::Record;
}
int urgency(TaskKind k) {
    constexpr int order[] = {3, 6, 5, 4, 7, 2, 1, 0, 6};
    return order[idx(k)];
}
double suppliesFor(ItemKind k) { ///< what one of them costs to use
    constexpr double price[] = {1, 4, 6, 1, 5, 12};
    return price[idx(k)];
}
} // namespace

ControlledScene* Simulation::controlled(Id incident) {
    for (auto s = w.emergency.scenes.rbegin(); s != w.emergency.scenes.rend(); ++s)
        if (s->incident == incident) return s->stage == SceneStage::Over ? nullptr : &*s;
    return nullptr;
}
const ControlledScene* Simulation::controlled(Id incident) const { return const_cast<Simulation*>(this)->controlled(incident); }

bool Simulation::does(const Unit& u, Capability cap) const {
    return u.vehicle != kNone && provides(at(w.vehicles, u.vehicle).kind, cap) && at(w.agencies, u.agency).can[idx(cap)];
}

void Simulation::noteScene(ControlledScene& s, std::string text) { s.notes.push_back({w.now, std::move(text)}); }

void Simulation::chargeScene(ControlledScene& s, double cost) {
    const Id lead = at(w.incidents, s.incident).lead;
    if (lead == kNone) return;
    Agency& ag = at(w.agencies, lead);
    ag.balance -= cost, ag.spentEquipment += cost;
    s.cost += cost;
}

/// The first crew of any service looks round and decides what has to be closed off.
void Simulation::sceneBegins(Id incident, Id unit) {
    const Incident& inc = at(w.incidents, incident);
    for (const auto& s : w.emergency.scenes)
        if (s.incident == incident) return;
    const std::string& key = def(inc).key;
    SceneKind kind = SceneKind::Hazard;
    if (key == "traffic_collision")
        kind = SceneKind::Traffic;
    else if (key == "homicide" || (key == "violent_crime" && inc.severity > 0.2) ||
             (key == "property_crime" && inc.severity > 0.3))
        kind = SceneKind::Crime;
    else if (key == "fire")
        kind = SceneKind::Fire;
    else if (key == "building_collapse")
        kind = SceneKind::Collapse;
    else if (key == "industrial_accident")
        kind = SceneKind::Industrial;
    else if (key == "flooding")
        kind = SceneKind::Flood;
    else if (key != "infrastructure_failure" && key != "storm_damage")
        return;
    Place centre = at(w.vehicles, at(w.units, unit).vehicle).place;
    if (const Place* spot = spotOf(incident))
        centre = *spot;
    else if (inc.building != kNone)
        centre = doorstep(inc.building);
    const Id node = nodeOf(centre);
    if (node == kNone || centre.kind != PlaceKind::Point) return;
    Id street = kNone;
    double least = 1e18;
    for (Id e : at(w.nodes, node).edges)
        if (at(w.edges, e).kind != RoadKind::Water && at(w.edges, e).length >= 12)
            if (const double d = roadFoot(w, at(w.edges, e), centre.x, centre.y).away; d < least) least = d, street = e;
    if (street == kNone) return;

    Rng& r = w.emergency.rng;
    const Edge& e = at(w.edges, street);
    const RoadFoot foot = roadFoot(w, e, centre.x, centre.y);
    const auto rightOf = [&](double x, double y, double along) {
        const RoadSpot m = streetSpot(street, along, 0);
        return -(x - m.x) * std::sin(m.heading) + (y - m.y) * std::cos(m.heading);
    };
    ControlledScene s;
    s.incident = incident, s.edge = street, s.building = inc.building, s.kind = kind;
    s.x = centre.x, s.y = centre.y, s.heading = centre.heading;
    s.t = s.since = w.now;
    constexpr double extent[] = {13, 8, 30, 34, 30, 40, 12};
    double low = foot.along - extent[idx(kind)], high = foot.along + extent[idx(kind)];
    for (const auto& c : w.emergency.crashes)
        if (c.incident == incident)
            for (const auto& p : c.parties) {
                const Place& car = at(w.vehicles, p.vehicle).place;
                if (car.kind != PlaceKind::Point) continue;
                s.vehicles.push_back(p.vehicle);
                const double a = roadFoot(w, e, car.x, car.y).along;
                low = std::min(low, a - 11), high = std::max(high, a + 11);
            }
    s.low = std::clamp(low, 3.0, e.length - 5), s.high = std::clamp(high, s.low + 2, e.length - 3);
    s.side = rightOf(centre.x, centre.y, foot.along) < 0 ? -1 : 1;
    // A road that is closed for the incident stays so until this scene is over.
    const bool wide =
        kind == SceneKind::Fire || kind == SceneKind::Collapse || kind == SceneKind::Industrial || kind == SceneKind::Flood;
    if (inc.blocking) {
        s.closed = true;
        at(w.incidents, incident).blocking = false;
    } else if (wide) {
        s.closed = true;
        closeEdge(street);
    }

    const auto kerb = [&](double along, int side) {
        return e.points.empty() ? roadWidth(e.kind) / 2 : roadColumn(e, along, true, side > 0 ? 0 : 1);
    };
    const auto put = [&](ItemKind k, double along, double right, double alongTo, double rightTo, int seconds) {
        const RoadSpot p = streetSpot(street, along, right), q = streetSpot(street, alongTo, rightTo);
        SceneItem i;
        i.kind = k, i.x = p.x, i.y = p.y, i.toX = q.x, i.toY = q.y, i.heading = p.heading;
        SceneTask t;
        t.kind = TaskKind::Place, t.item = sizeOf(s.items);
        t.x = (p.x + q.x) / 2, t.y = (p.y + q.y) / 2, t.heading = p.heading, t.seconds = seconds;
        s.items.push_back(i), s.tasks.push_back(t);
    };
    for (const double end : {s.low, s.high}) {
        const double outward = end == s.low ? -1 : 1, right = kerb(end, 1), left = -kerb(end, -1);
        if (s.closed) {
            const int n = std::clamp(static_cast<int>(std::ceil((right - left) / 2.9)), 2, 6);
            for (int k = 0; k < n; ++k) {
                const double at_ = left + (right - left) * (k + 0.5) / n;
                put(ItemKind::Barrier, end, at_, end, at_, 11);
            }
        } else if (kind != SceneKind::Crime) { // a taper that leads the traffic round it
            for (int k = 0; k < 4; ++k) {
                const double across = s.side * (kerb(end, s.side) - 0.4 - 0.75 * (3 - k)), along = end + outward * 1.6 * (3 - k);
                put(ItemKind::Cone, std::clamp(along, 1.0, e.length - 1), across, std::clamp(along, 1.0, e.length - 1), across,
                    5);
            }
        }
        if (kind != SceneKind::Traffic) // across the pavement
            put(ItemKind::Tape, end, s.side * (kerb(end, s.side) + kTapeNear), end, s.side * (kerb(end, s.side) + kTapeFar), 13);
    }
    if (kind == SceneKind::Crime) {
        const double a = kerb(s.low, s.side), b = kerb(s.high, s.side);
        put(ItemKind::Tape, s.low, s.side * (a + kTapeNear), s.high, s.side * (b + kTapeNear), 16);
        put(ItemKind::Tape, s.low, s.side * (a + kTapeFar), s.high, s.side * (b + kTapeFar), 16);
    }
    if (const int hour = static_cast<int>(w.now % kDay / kHour); hour >= 19 || hour < 6) {
        const double k = s.side * (kerb(foot.along, s.side) + 0.8);
        put(ItemKind::Lamp, (s.low + foot.along) / 2, k, (s.low + foot.along) / 2, k, 25);
    }

    // What lies there. Most of it is worth something, not all of it will be noticed.
    const auto lies = [&](FindingKind k) {
        for (int n = 0; n < 8; ++n) {
            const double along = r.range(s.low + 1.5, s.high - 1.5), u = r.uniform();
            const double k0 = kerb(along, s.side);
            const double right = kind == SceneKind::Traffic ? s.side * lerp(0.6, k0 - 0.5, u) : s.side * (k0 + lerp(0.7, 2.8, u));
            const RoadSpot p = streetSpot(street, along, right);
            if (!clearOfCars(p.x, p.y)) continue;
            Finding f;
            f.kind = k, f.x = p.x, f.y = p.y;
            f.strength = r.range(0.2, 0.75);
            s.findings.push_back(f);
            return;
        }
    };
    const int many = 1 + static_cast<int>(3 * inc.severity + r.uniform());
    for (int k = 0; k < many; ++k) {
        const double u = r.uniform();
        if (kind == SceneKind::Traffic) lies(u < 0.55 ? FindingKind::Debris : FindingKind::TyreMarks);
        if (kind == SceneKind::Crime)
            lies(u < 0.4 ? FindingKind::Object : u < 0.7 ? FindingKind::Footprints : FindingKind::Fragment);
        if (kind == SceneKind::Fire) lies(u < 0.6 ? FindingKind::BurnPattern : FindingKind::Defect);
        if (kind == SceneKind::Collapse || kind == SceneKind::Industrial)
            lies(u < 0.6 ? FindingKind::Defect : FindingKind::Fragment);
    }
    if (kind == SceneKind::Fire) { // it has been burning since before anybody called
        const double minutes = static_cast<double>(w.now - inc.created) / kMinute;
        s.heat = s.peak = clamp01(0.2 + 0.55 * inc.severity + 0.2 * std::min(1.0, minutes / 40));
    }
    if (kind == SceneKind::Flood) s.heat = s.peak = clamp01(0.3 + 0.7 * inc.severity);
    noteScene(s, std::string("The first crew takes charge of the ") + kSceneKindNames[idx(kind)] + " scene");
    ++w.emergency.stats.scenes;
    w.emergency.scenes.push_back(std::move(s));
    schedule(w.now + kSceneStep, EventType::SceneStep, incident);
}

/// Any crew that arrives joins those of its own service.
void Simulation::sceneArrived(Id unit) {
    const Unit& u = at(w.units, unit);
    if (!w.society.enabled || u.incident == kNone || isVessel(at(w.vehicles, u.vehicle).kind)) return;
    sceneBegins(u.incident, unit);
    ControlledScene* s = controlled(u.incident);
    if (!s || u.crew.empty()) return;
    const Role role = does(u, Capability::Command)                                          ? Role::Command
                      : does(u, Capability::Medical)                                        ? Role::Care
                      : does(u, Capability::Fire) && s->kind == SceneKind::Fire             ? Role::Fire
                      : does(u, Capability::Rescue)                                         ? Role::Rescue
                      : does(u, Capability::Forensic) || does(u, Capability::Investigation) ? Role::Examination
                                                                                            : Role::Traffic;
    auto& all = s->services;
    auto mine =
        std::find_if(all.begin(), all.end(), [&](const SceneService& k) { return k.agency == u.agency && k.role == role; });
    if (mine == all.end()) {
        SceneService k;
        k.agency = u.agency, k.role = role, k.leader = u.crew[0], k.arrived = w.now;
        all.push_back(k);
        mine = all.end() - 1;
        noteScene(*s, at(w.agencies, u.agency).shortName + " takes on " + kRoleLabels[idx(role)]);
    } else if (at(w.people, u.crew[0]).rank > at(w.people, mine->leader).rank) {
        mine->leader = u.crew[0]; // the senior one present leads their own people
    }
    mine->left = 0;
}

std::vector<Id> Simulation::crewsAt(const ControlledScene& s) const {
    std::vector<Id> out;
    for (const auto* list : {&at(w.incidents, s.incident).units, &s.units})
        for (Id u : *list)
            if (at(w.units, u).incident == s.incident && at(w.units, u).status == UnitStatus::OnScene &&
                !std::count(out.begin(), out.end(), u))
                out.push_back(u);
    return out;
}

/// What the crews at a scene ask for beyond what such a call usually takes.
std::vector<Capability> Simulation::sceneWants(Id incident) const {
    std::vector<Capability> out;
    const ControlledScene* s = controlled(incident);
    if (!s) return out;
    int trapped = 0;
    for (const auto& k : w.emergency.trapped) trapped += k.incident == incident && !k.freed;
    if (trapped) out.push_back(Capability::Rescue);
    if (trapped > 2) out.push_back(Capability::Rescue);
    if (s->wanted && s->stage == SceneStage::Examination) out.push_back(Capability::Forensic);
    const auto crews = crewsAt(*s);
    const auto here = [&](Capability c) {
        return std::any_of(crews.begin(), crews.end(), [&](Id u) { return does(at(w.units, u), c); });
    };
    if (!s->secured && !here(Capability::Patrol)) out.push_back(Capability::Patrol);
    if (s->stage < SceneStage::Clearing && s->services.size() > 2 && at(w.incidents, incident).severity > 0.55)
        out.push_back(Capability::Command);
    return out;
}

/// Whether a crew still has something to do at a scene, whatever the incident itself needs.
bool Simulation::sceneNeeds(Id incident, const Unit& u) const {
    const ControlledScene* s = controlled(incident);
    if (!s) return false;
    bool trapped = false;
    for (const auto& k : w.emergency.trapped) trapped |= k.incident == incident && !k.freed;
    if (does(u, Capability::Rescue) && trapped) return true;
    if (does(u, Capability::Fire) && s->kind == SceneKind::Fire && s->heat > 0.04) return true;
    if (does(u, Capability::Command)) return s->stage < SceneStage::Clearing;
    if ((does(u, Capability::Forensic) || does(u, Capability::Investigation)) && s->stage == SceneStage::Examination) return true;
    if (!does(u, Capability::Patrol)) return false;
    for (Id o : crewsAt(*s)) // one police crew stays until the end
        if (o != u.id && o < u.id && does(at(w.units, o), Capability::Patrol)) return !s->secured;
    return true;
}

/// An incident is not over while somebody is trapped or it still burns.
bool Simulation::sceneHolds(Incident& inc) {
    const ControlledScene* s = controlled(inc.id);
    bool holds = false;
    for (const auto& k : w.emergency.trapped) holds |= k.incident == inc.id && !k.freed;
    const auto& needs = def(inc).needs;
    if (s && s->kind == SceneKind::Fire)
        for (size_t i = 0; i < needs.size() && i < inc.work.size(); ++i)
            if (needs[i].capability == kCapabilityNames[idx(Capability::Fire)]) {
                inc.work[i] = s->heat > 0.04 ? std::max(inc.work[i], 8.0) : 0;
                holds |= s->heat > 0.04;
            }
    if (holds && !inc.work.empty()) inc.work[0] = std::max(inc.work[0], 8.0);
    return holds;
}

/// The incident is over. Who stays, because the place is not finished?
std::vector<Id> Simulation::sceneKeeps(Id incident, const std::vector<Id>& units) {
    std::vector<Id> stay;
    ControlledScene* s = controlled(incident);
    if (!s) return stay;
    bool police = false, engine = false;
    for (Id id : units) {
        const Unit& u = at(w.units, id);
        if (u.status != UnitStatus::OnScene || u.crew.empty()) continue;
        if (does(u, Capability::Patrol) && !police)
            police = true;
        else if (does(u, Capability::Fire) && s->kind == SceneKind::Fire && s->peak > 0.3 && !engine)
            engine = true;
        else if (!(does(u, Capability::Forensic) || does(u, Capability::Investigation)) || s->stage >= SceneStage::Clearing)
            continue;
        stay.push_back(id);
    }
    s->units.insert(s->units.end(), stay.begin(), stay.end());
    if (!stay.empty()) noteScene(*s, "The incident is over; the work at the scene goes on");
    return stay;
}

/// Asks for one more crew of a kind, without blue lights.
bool Simulation::sendToScene(ControlledScene& s, Capability cap) {
    const Incident& inc = at(w.incidents, s.incident);
    Id best = kNone;
    double bestScore = -1e18;
    for (const auto& u : w.units) {
        if (u.incident != kNone || u.crew.empty() || u.ending || !does(u, cap) || u.shiftEnds - w.now < 40 * kMinute ||
            (u.status != UnitStatus::Station && u.status != UnitStatus::Patrolling && u.status != UnitStatus::Returning) ||
            (u.status == UnitStatus::Station && !crewTogether(u)) || engaged(u.id))
            continue;
        double x, y, h;
        vehiclePosition(at(w.vehicles, u.vehicle), x, y, h);
        const double score = -(std::abs(x - s.x) + std::abs(y - s.y)) / 1000 - (u.agency == inc.lead ? 0 : 6);
        if (score > bestScore) bestScore = score, best = u.id;
    }
    if (best == kNone) return false;
    Unit& u = at(w.units, best);
    u.incident = s.incident;
    setDuty(u, Duty::Response);
    const bool active = inc.status == IncidentStatus::Reported || inc.status == IncidentStatus::OnScene;
    (active ? at(w.incidents, s.incident).units : s.units).push_back(best);
    quiet_ = true;
    sendUnit(best, inc.node, UnitStatus::Responding);
    quiet_ = false;
    return true;
}

void Simulation::sceneStep(Id incident) {
    if (!controlled(incident)) return;
    Rng& r = w.emergency.rng;
    {
        ControlledScene& s = *controlled(incident);
        // Whoever was called away leaves their task to somebody else.
        for (auto& t : s.tasks) {
            if (t.done || t.person == kNone) continue;
            auto& beats = w.society.beats;
            const auto busy = std::find_if(beats.begin(), beats.end(), [&](const Beat& b) {
                return b.person == t.person && b.chore == choreOf(t.kind) && at(w.units, b.unit).incident == incident &&
                       std::hypot(b.goal.x - t.x, b.goal.y - t.y) < kAtHand;
            });
            if (busy == beats.end()) {
                t.person = kNone;
            } else if (!busy->there && w.now - busy->until > kGivesUp && onGround(t.kind)) {
                t.done = true, t.person = kNone;
                const Place& me = at(w.people, busy->person).body.at;
                busy->goal.x = me.x, busy->goal.y = me.y;
            }
        }
        s.units.erase(std::remove_if(s.units.begin(), s.units.end(),
                                     [&](Id u) { return at(w.units, u).incident != incident || at(w.units, u).crew.empty(); }),
                      s.units.end());
        for (auto& k : s.services) {
            k.crews = 0;
            for (Id u : crewsAt(s)) k.crews += at(w.units, u).agency == k.agency;
            if (!k.crews && !k.left) k.left = w.now;
        }
        // Rain and passing feet take away what nobody protects.
        const double wet = w.weather == Weather::Storm ? 3 : w.weather == Weather::Rain || w.weather == Weather::Snow ? 1.6 : 0.5;
        if (s.stage < SceneStage::Clearing)
            for (auto& f : s.findings)
                if (!f.found && !f.lost && r.chance((s.secured ? 0.0002 : 0.0008) * wet)) f.lost = true, ++w.emergency.stats.lost;
    }
    if (controlled(incident)->kind == SceneKind::Fire) fireStep(incident);
    if (ControlledScene& s = *controlled(incident); s.kind == SceneKind::Flood && s.heat > 0) { // the water drains by itself
        const double fall = w.weather == Weather::Storm ? 0.0004 : w.weather == Weather::Rain ? 0.0011 : 0.002;
        s.heat = std::max(0.0, s.heat - fall);
        if (s.heat < 0.04) s.heat = 0, noteScene(s, "The water has drained away");
    }
    rescueStep(incident);

    ControlledScene& s = *controlled(incident);
    const auto status = at(w.incidents, incident).status;
    const bool active = status == IncidentStatus::Reported || status == IncidentStatus::OnScene;
    const auto open = [&](auto... kinds) {
        return std::any_of(s.tasks.begin(), s.tasks.end(),
                           [&](const SceneTask& t) { return !t.done && ((t.kind == kinds) || ...); });
    };
    if (!s.secured && !open(TaskKind::Place)) {
        s.secured = true;
        ++w.emergency.stats.secured;
        noteScene(s, s.closed ? "The road is closed and the area secured" : "The area is secured");
    }
    bool trapped = false;
    for (const auto& k : w.emergency.trapped) trapped |= k.incident == incident && !k.freed;
    const auto crews = crewsAt(s);
    const auto here = [&](Capability c) {
        return std::any_of(crews.begin(), crews.end(), [&](Id u) { return does(at(w.units, u), c); });
    };
    const auto coming = [&](Capability c) {
        for (const auto* list : {&at(w.incidents, incident).units, &s.units})
            for (Id u : *list)
                if (at(w.units, u).incident == incident && at(w.units, u).status == UnitStatus::Responding &&
                    does(at(w.units, u), c))
                    return true;
        return false;
    };
    if (s.stage == SceneStage::Response && s.secured && !trapped && s.heat < 0.04 && !hostileAt(incident)) {
        const Incident& inc = at(w.incidents, incident);
        if (!s.findings.empty()) {
            s.stage = SceneStage::Examination, s.since = w.now;
            for (Id k = 0; k < sizeOf(s.findings); ++k) {
                const Finding& f = at(s.findings, k);
                SceneTask t;
                t.kind = TaskKind::Examine, t.item = k, t.x = f.x + 0.5, t.y = f.y;
                t.heading = 3.14159265358979, t.seconds = r.between(50, 130);
                s.tasks.push_back(t);
            }
            bool grave = def(inc).key == "homicide" || inc.severity > 0.45;
            for (const auto& p : w.society.patients) grave |= p.incident == incident && p.harm > 0.5;
            s.wanted = grave;
            s.asked = w.now;
            noteScene(s, grave ? "Specialists are asked to examine the scene" : "The crew begins to examine the scene");
        } else if (!active) {
            s.stage = SceneStage::Clearing, s.since = w.now;
        }
    } else if (s.stage == SceneStage::Examination) {
        const bool experts = here(Capability::Forensic) || here(Capability::Investigation);
        if (s.wanted && !experts && !coming(Capability::Forensic) && !coming(Capability::Investigation) &&
            (w.now - s.asked) % (5 * kMinute) < kSceneStep) // a free van first, then any detective
            if (!sendToScene(s, Capability::Forensic) && w.now - s.asked > 8 * kMinute) sendToScene(s, Capability::Investigation);
        const bool late = w.now - s.since > kLongestExamination;
        if ((!open(TaskKind::Examine, TaskKind::Record) || late) && !active) {
            s.stage = SceneStage::Clearing, s.since = w.now;
            const auto kept = std::count_if(s.findings.begin(), s.findings.end(), [](const Finding& f) { return f.recorded; });
            noteScene(s, kept ? std::to_string(kept) + " of what lay there is on record" : "Nothing that was found is of use");
        }
    }
    if (s.stage == SceneStage::Clearing) {
        bool begun = false;
        for (const auto& t : s.tasks) begun |= t.kind == TaskKind::Collect;
        if (!begun) {
            for (auto& t : s.tasks) t.done = true;
            for (Id k = 0; k < sizeOf(s.items); ++k) {
                const SceneItem& i = at(s.items, k);
                if (!i.there) continue;
                SceneTask t;
                t.kind = TaskKind::Collect, t.item = k, t.x = (i.x + i.toX) / 2, t.y = (i.y + i.toY) / 2, t.heading = i.heading;
                t.seconds = i.kind == ItemKind::Barrier ? 9 : 5;
                s.tasks.push_back(t);
            }
            for (Id v : s.vehicles) strand(v);
        }
        bool standing = false; // the wrecks are gone before the road opens
        for (Id v : s.vehicles) standing |= at(w.vehicles, v).place.kind == PlaceKind::Point && at(w.vehicles, v).mover == kNone;
        if (!open(TaskKind::Collect) && (!standing || w.now - s.since > 3 * kHour)) return sceneEnds(incident, true);
    }
    // Somebody has to be there until it is finished.
    if (!active) {
        const bool police = here(Capability::Patrol);
        const bool watched = s.kind == SceneKind::Fire && w.now - at(w.incidents, incident).closed < kFireWatch;
        std::vector<Id> go;
        for (Id u : std::vector<Id>(s.units)) { // others may be sent for meanwhile
            const Unit& k = at(w.units, u);
            if (k.status != UnitStatus::OnScene) continue;
            const bool tired = w.now > k.shiftEnds + 15 * kMinute;
            if (does(k, Capability::Fire) && !watched && s.heat < 0.04) go.push_back(u);
            if ((does(k, Capability::Forensic) || does(k, Capability::Investigation)) && s.stage == SceneStage::Clearing)
                go.push_back(u);
            if (does(k, Capability::Patrol) && tired) {
                int others = 0;
                for (Id o : crews)
                    others += o != u && does(at(w.units, o), Capability::Patrol) && w.now < at(w.units, o).shiftEnds;
                if (others || w.now > k.shiftEnds + 2 * kHour)
                    go.push_back(u);
                else if (!coming(Capability::Patrol))
                    sendToScene(s, Capability::Patrol);
            }
        }
        for (Id u : go) {
            s.units.erase(std::remove(s.units.begin(), s.units.end(), u), s.units.end());
            releaseUnit(u);
        }
        if (!police && !coming(Capability::Patrol)) {
            if (!s.over) s.over = w.now;
            if (w.now - s.over > kNobodyComes) return sceneEnds(incident, false);
            if ((w.now - s.over) % (5 * kMinute) < kSceneStep) sendToScene(s, Capability::Patrol);
        } else {
            s.over = 0;
        }
    }
    schedule(w.now + kSceneStep, EventType::SceneStep, incident);
}

/// Everything is taken away and the street is a street again.
void Simulation::sceneEnds(Id incident, bool orderly) {
    ControlledScene& s = *controlled(incident);
    if (!orderly) { // the roads department collects what is left
        ++w.emergency.stats.unattended;
        for (auto& f : s.findings)
            if (!f.recorded && !f.lost) f.lost = true, ++w.emergency.stats.lost;
        noteScene(s, "No crew could stay; the scene was given up");
        chargeScene(s, 400);
        for (Id v : s.vehicles) strand(v);
    } else {
        noteScene(s, s.closed ? "The road is open again" : "The scene is released");
        ++w.emergency.stats.reopened;
    }
    s.stage = SceneStage::Over;
    s.over = w.now;
    if (s.closed) openEdge(s.edge), s.closed = false;
    for (auto& i : s.items) i.there = false;
    s.tasks.clear(), s.items.clear();
    std::vector<Id> units;
    units.swap(s.units);
    const auto status = at(w.incidents, incident).status;
    if (status != IncidentStatus::Reported && status != IncidentStatus::OnScene) {
        auto& spots = w.society.spots;
        spots.erase(std::remove_if(spots.begin(), spots.end(), [&](const Spot& k) { return k.incident == incident; }),
                    spots.end());
    }
    for (Id u : units)
        if (at(w.units, u).incident == incident) releaseUnit(u);
}

/// People who are violent or armed come first; nobody lays out cones meanwhile.
bool Simulation::hostileAt(Id incident) const {
    return std::any_of(w.society.contacts.rbegin(), w.society.contacts.rend(), [&](const PoliceContact& k) {
        return k.incident == incident &&
               (k.stage == ContactStage::Standoff || k.stage == ContactStage::Struggle || k.stage == ContactStage::Chase);
    });
}

/// The next task at a scene for a member of a crew, if there is one for them.
bool Simulation::sceneChore(Beat& b) {
    const Unit& u = at(w.units, b.unit);
    if (u.incident == kNone) return false;
    if (controlled(u.incident) && b.there) sceneDone(b);
    ControlledScene* s = controlled(u.incident);
    if (!s || u.status != UnitStatus::OnScene || hostileAt(u.incident)) return false;
    if (b.chore == Chore::Carry && !b.there) return true; // set by what was just finished
    const Place& me = at(w.people, b.person).body.at;
    const bool police = does(u, Capability::Patrol), fire = does(u, Capability::Fire), rescue = does(u, Capability::Rescue);
    const bool expert = does(u, Capability::Forensic) || does(u, Capability::Investigation);
    const bool wait = s->wanted && w.now - s->asked < kPatrolExamines;
    bool otherPolice = police;
    for (Id o : crewsAt(*s)) otherPolice |= does(at(w.units, o), Capability::Patrol);
    const auto may = [&](TaskKind k) {
        switch (k) {
        case TaskKind::Place:
        case TaskKind::Collect:
            return police || ((fire || rescue) && !otherPolice);
        case TaskKind::Examine:
        case TaskKind::Record:
            return expert || (police && !wait);
        case TaskKind::Hose:
            return fire;
        case TaskKind::Search:
        case TaskKind::Free:
            return fire || rescue;
        default:
            return police;
        }
    };
    SceneTask* best = nullptr;
    double least = 1e18;
    for (auto& t : s->tasks) {
        if (t.done || t.person != kNone || !may(t.kind)) continue;
        const double score = 1000.0 * urgency(t.kind) + std::hypot(t.x - me.x, t.y - me.y);
        if (score < least) least = score, best = &t;
    }
    const Id node = at(w.edges, s->edge).from;
    b.there = false;
    if (best) {
        for (auto& t : s->tasks)
            if (t.person == b.person) t.person = kNone; // left when they were called away
        best->person = b.person;
        if (onGround(best->kind)) // a car may have come to stand there, or it lies behind a wall
            for (int k = 0; k < 160; ++k) {
                const double x = best->x + 0.05 * k * std::cos(2.4 * k), y = best->y + 0.05 * k * std::sin(2.4 * k);
                if (!clearOfCars(x, y) || !outside(x, y)) continue;
                best->x = x, best->y = y;
                break;
            }
        b.chore = choreOf(best->kind);
        b.goal = {PlaceKind::Point, node, best->x, best->y, best->heading};
        b.lasts = best->seconds;
        return true;
    }
    if ((police && s->closed) || (expert && s->stage == SceneStage::Examination)) { // at one end, facing whoever comes
        const int member = static_cast<int>(std::find(u.crew.begin(), u.crew.end(), b.person) - u.crew.begin());
        const bool high = (b.unit + member + b.step / 4) % 2;
        const RoadSpot p = streetSpot(s->edge, high ? s->high - 2 : s->low + 2, s->side * 1.2);
        b.chore = Chore::Guard;
        b.goal = {PlaceKind::Point, node, p.x, p.y, p.heading + (high ? 0 : 3.14159265358979)};
        b.lasts = 90 + 20 * (b.step % 3);
        ++b.step;
        // Not where a vehicle or somebody else stands: rather further in from the barrier.
        const double in = high ? -1 : 1;
        for (int k = 0; k < 8; ++k) {
            b.goal.x = p.x + in * k * 1.5 * std::cos(p.heading), b.goal.y = p.y + in * k * 1.5 * std::sin(p.heading);
            giveRoom(b);
            if (clearOfCars(b.goal.x, b.goal.y)) break;
        }
        return true;
    }
    return false;
}

/// Somebody has finished the task they were at.
void Simulation::sceneDone(Beat& b) {
    const Id incident = at(w.units, b.unit).incident;
    ControlledScene& s = *controlled(incident);
    const auto found =
        std::find_if(s.tasks.begin(), s.tasks.end(), [&](const SceneTask& t) { return t.person == b.person && !t.done; });
    if (found == s.tasks.end()) return;
    SceneTask& t = *found;
    t.person = kNone;
    if (b.chore != choreOf(t.kind) || std::hypot(b.goal.x - t.x, b.goal.y - t.y) >= kAtHand) return; // called away meanwhile
    Rng& r = w.emergency.rng;
    const Person& p = at(w.people, b.person);
    const Unit& u = at(w.units, b.unit);
    const bool expert = does(u, Capability::Forensic) || does(u, Capability::Investigation);
    switch (t.kind) {
    case TaskKind::Place: {
        SceneItem& i = at(s.items, t.item);
        i.there = true, i.t = w.now;
        t.done = true;
        chargeScene(s, suppliesFor(i.kind));
        return;
    }
    case TaskKind::Collect:
        at(s.items, t.item).there = false;
        t.done = true;
        return;
    case TaskKind::Examine: {
        Finding& f = at(s.findings, t.item);
        t.done = true;
        ++w.emergency.stats.examined;
        chargeScene(s, expert ? 90 : 10);
        if (f.lost || !r.chance(clamp01(0.25 + 0.5 * p.skill + (expert ? 0.25 : 0)))) return; // overlooked, or gone
        f.found = true, f.by = b.person, f.t = w.now;
        SceneItem mark;
        mark.kind = ItemKind::Marker, mark.x = mark.toX = f.x, mark.y = mark.toY = f.y, mark.t = w.now, mark.there = true;
        SceneTask next;
        next.kind = TaskKind::Record, next.item = t.item, next.x = t.x, next.y = t.y + 0.6, next.heading = -1.5707963;
        next.seconds = r.between(25, 60);
        s.items.push_back(mark);
        s.tasks.push_back(next); // `t` is no longer valid
        return;
    }
    case TaskKind::Record: {
        Finding& f = at(s.findings, t.item);
        t.done = true;
        f.recorded = true;
        // Careful work keeps its value; hurried work by people without the training loses some of it.
        f.strength = clamp01(f.strength * (expert ? 0.85 + 0.3 * p.skill : 0.55 + 0.3 * p.skill));
        ++w.emergency.stats.recorded;
        noteScene(s, p.name + " records " + kFindingKindNames[idx(f.kind)]);
        findingToFile(incident, f);
        return;
    }
    default:
        return rescueDone(b, static_cast<size_t>(&t - s.tasks.data()));
    }
}

/// What was recorded becomes part of the file. It may point to the wrong person, and nobody notices that at the time.
void Simulation::findingToFile(Id incident, const Finding& f) {
    Rng& r = w.emergency.rng;
    if (const Id file = caseOf(incident); file != kNone) {
        for (const auto& o : w.society.offences) {
            if (o.incident != incident) continue;
            const bool right = r.chance(0.55 + 0.4 * f.strength);
            const Id who = right ? o.offender : lookalike(o.offender);
            if (who != kNone) at(w.society.cases, file).clues.push_back({ClueKind::Trace, who, 0.7 * f.strength, w.now});
            break;
        }
    }
    for (auto& v : w.investigations)
        if (v.incident == incident && v.open && !v.accountability) v.evidence = clamp01(v.evidence + 0.12 * f.strength);
}

/// A file that is opened later takes up what has already been recorded, and suffers from what was lost.
void Simulation::sceneToFile(Investigation& v) {
    for (const auto& other : w.investigations)
        if (other.id != v.id && other.incident == v.incident) return; // that file has it already
    for (const auto& s : w.emergency.scenes) {
        if (s.incident != v.incident) continue;
        for (const auto& f : s.findings)
            if (f.recorded)
                findingToFile(v.incident, f);
            else if (f.lost)
                v.evidence = clamp01(v.evidence - 0.03);
    }
}

/// People on foot are led round what is taped off.
void Simulation::roundScene(Mover& m, Id edge) {
    m.swerves.clear();
    const Edge& e = at(w.edges, edge);
    for (auto& s : w.emergency.scenes) {
        if (s.stage == SceneStage::Over || s.edge != edge || (e.from == m.node ? 1 : -1) != s.side) continue;
        if (std::none_of(s.items.begin(), s.items.end(), [](const SceneItem& i) { return i.kind == ItemKind::Tape && i.there; }))
            continue;
        const double from = s.side > 0 ? s.low : e.length - s.high, to = s.side > 0 ? s.high : e.length - s.low;
        m.swerves.push_back({from - 13, to + 13, -3.3});
        ++s.diverted, ++w.emergency.stats.diverted;
    }
}

} // namespace metro
