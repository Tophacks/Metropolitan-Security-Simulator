// SPDX-License-Identifier: Apache-2.0
// Specialist teams at dangerous incidents: negotiators, medics who go in under protection, crews who bring people out, and
// technicians with a drone or a small robot. Officers at the scene ask for them, their duty officer decides, and a team comes
// only if one is on duty, equipped, free and allowed to help. They take part in the same standoffs, clashes and rescues as
// everybody else. What they do is a set of abstract game behaviours.
#include "Establishment/Establishment.h"
#include "Institutions/Fleet.h"
#include "Intelligence/Threat.h"
#include "World/Simulation.h"
#include "World/Street.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr SimTime kPassedOn = 12, kAskAnew = 4 * kMinute, kLookAgain = 45, kGiveUpAfter = 15 * kMinute;
constexpr double kEyes = 26;         ///< metres from which a device shows a person
constexpr double kFlies = 8;         ///< metres a second of a drone
constexpr double kRolls = 1.3;       ///< of a robot on wheels
constexpr double kHeight = 24;       ///< at which a drone hovers, above the trees
constexpr double kFromKerb = 1.3;    ///< metres
constexpr double kReachOfTeam = 260; ///< how far from its vehicle a rescue crew goes

Capability authorityFor(Specialism k) {
    return k == Specialism::Negotiation ? Capability::Patrol
           : k == Specialism::Medical   ? Capability::Medical
                                        : Capability::Tactical;
}
bool open(const Support& s) { return s.stage != SupportStage::Refused && s.stage != SupportStage::Over; }
} // namespace

/// What a crew is here for, if it belongs to one of these divisions and came in the division's own vehicle.
int Simulation::specialistOf(const Unit& u) const {
    const est::State& e = w.establishment;
    if (!w.law.enabled || u.vehicle < 0 || u.vehicle >= sizeOf(e.vehicleDivision)) return -1;
    const Id d = at(e.vehicleDivision, u.vehicle);
    if (d == kNone || std::none_of(u.crew.begin(), u.crew.end(), [&](Id p) { return at(e.members, p).division == d; })) return -1;
    switch (at(e.divisions, d).kind) {
    case est::DivisionKind::Negotiation:
        return at(w.vehicles, u.vehicle).kind == VehicleKind::SupportVan ? static_cast<int>(Specialism::Negotiation) : -1;
    case est::DivisionKind::TacticalMedical:
        return static_cast<int>(Specialism::Medical);
    case est::DivisionKind::ArmouredRescue:
        return static_cast<int>(Specialism::Rescue);
    case est::DivisionKind::TechnicalSupport:
        return static_cast<int>(Specialism::Technical);
    default:
        return -1;
    }
}

/// Teams whose vehicle serves no other purpose stay out of the ordinary work of patrol crews.
bool Simulation::standsBack(const Unit& u) const {
    if (u.vehicle == kNone) return false;
    const VehicleKind k = at(w.vehicles, u.vehicle).kind;
    return k == VehicleKind::SupportVan || k == VehicleKind::ArmouredRescue;
}

/// Near somebody armed who has not given up, or between two groups that fight.
bool Simulation::underThreat(const Place& there) const {
    const Society& s = w.society;
    if (const Engagement* e = engagementNow(); e && e->fighting && std::hypot(e->x - there.x, e->y - there.y) < 130) return true;
    for (const auto& c : s.clashes)
        if (c.stage == ClashStage::Open && std::hypot(c.x - there.x, c.y - there.y) < 80) return true;
    return std::any_of(s.contacts.rbegin(), s.contacts.rend(), [&](const PoliceContact& k) {
        const Place& risk = at(w.civilians, k.civilian).body.at;
        return k.stage == ContactStage::Standoff && k.stance != Stance::Yielding && risk.kind == PlaceKind::Point &&
               std::hypot(risk.x - there.x, risk.y - there.y) < 60;
    });
}

const Place& Simulation::whereLies(const Patient& p) const {
    return p.officer != kNone ? at(w.people, p.officer).body.at : at(w.civilians, p.civilian).body.at;
}

/// Medics of a tactical team go in while others watch over them; ordinary ambulance crews wait until it is over.
bool Simulation::mayGoIn(const Unit& medics, const Patient& p) const {
    if (specialistOf(medics) != static_cast<int>(Specialism::Medical)) return false;
    const Place& there = whereLies(p);
    int watching = 0;
    for (const auto& u : w.units) {
        if (u.status != UnitStatus::OnScene || u.id == medics.id || !at(w.agencies, u.agency).can[idx(Capability::Patrol)])
            continue;
        double x, y, h;
        vehiclePosition(at(w.vehicles, u.vehicle), x, y, h);
        if (std::hypot(x - there.x, y - there.y) < 120) watching += sizeOf(u.crew);
    }
    return watching >= 2;
}

/// A medical team that was asked for also treats those nearby whom other calls are about.
bool Simulation::supportNear(const Unit& medics, const Patient& p) const {
    if (specialistOf(medics) != static_cast<int>(Specialism::Medical) || !supportNeeds(medics.incident, medics.id)) return false;
    double x, y, h;
    vehiclePosition(at(w.vehicles, medics.vehicle), x, y, h);
    return std::hypot(whereLies(p).x - x, whereLies(p).y - y) < 150;
}

bool Simulation::supportAsked(Specialism kind, Id incident) const {
    return std::any_of(w.society.supports.rbegin(), w.society.supports.rend(), [&](const Support& s) {
        return s.incident == incident && s.kind == kind && (open(s) || s.arrived || w.now - s.asked < kAskAnew);
    });
}

void Simulation::askSupport(Specialism kind, Id incident, Id contact, Id by) {
    if (!w.law.enabled || incident == kNone || supportAsked(kind, incident)) return;
    Support s;
    s.id = sizeOf(w.society.supports);
    s.kind = kind, s.incident = incident, s.contact = contact, s.by = by, s.asked = w.now;
    w.society.supports.push_back(s);
    if (by != kNone) send(MessageKind::AssistanceRequest, by, kNone, incident);
    if (contact >= 0 && by != kNone) // somebody there does it, unless the centre thought of it
        moment(at(w.society.contacts, contact), MomentKind::AskHelp, by, false, false, kSpecialismNames[idx(kind)]);
    schedule(w.now + kPassedOn, EventType::SupportStep, s.id);
}

/// Those in a standoff judge for themselves whether they need somebody who can talk, or eyes where nobody can stand.
void Simulation::wantSpecialists(PoliceContact& k, const std::vector<size_t>& fit, size_t speaker) {
    if (!w.law.enabled || k.stance == Stance::Yielding || w.now - k.since < 12) return;
    const Impression* v = &k.views[speaker];
    for (size_t i : fit)
        if (k.views[i].officer == k.coordinator) v = &k.views[i];
    if (v->armed < 0.45 || v->yields) return;
    const double urge = 0.02 + 0.07 * observerOf(v->officer).judgement;
    const bool talk = !supportAsked(Specialism::Negotiation, k.incident);
    const bool look = (k.building != kNone || !v->sees || v->armed > 0.7) && !supportAsked(Specialism::Technical, k.incident);
    if (talk && w.society.rng.chance(urge))
        askSupport(Specialism::Negotiation, k.incident, k.id, v->officer);
    else if (look && w.society.rng.chance(urge))
        askSupport(Specialism::Technical, k.incident, k.id, v->officer);
}

/// Somebody is hurt where an ordinary crew cannot go yet.
void Simulation::callRescuers(const Patient& p) {
    if (!w.law.enabled || p.stage != CareStage::Waiting || p.in.building != kNone || !underThreat(whereLies(p))) return;
    if (const Engagement* e = engagementNow(); e && e->fighting) return; // their commander has thought of it
    const Place there = whereLies(p);
    Id contact = kNone, by = kNone, incident = p.incident;
    for (const auto& k : w.society.contacts)
        if (k.stage == ContactStage::Standoff) {
            const Place& risk = at(w.civilians, k.civilian).body.at;
            if (std::hypot(risk.x - there.x, risk.y - there.y) < 60) contact = k.id, by = k.officer, incident = k.incident;
        }
    if (contact == kNone)
        for (const auto& c : w.society.clashes)
            if (c.stage == ClashStage::Open && c.incident != kNone && std::hypot(c.x - there.x, c.y - there.y) < 80)
                incident = c.incident;
    askSupport(Specialism::Medical, incident, contact, by);
    askSupport(Specialism::Rescue, incident, contact, by);
}

/// The nearest team of this kind that is on duty, free and allowed to come.
Id Simulation::freeTeam(const Incident& inc, Specialism kind) {
    const Agency& lead = at(w.agencies, inc.lead);
    const auto claims = jurisdictionFor(inc);
    const Capability cap = authorityFor(kind);
    Id best = kNone;
    double score = -1e18;
    for (const auto& u : w.units) {
        if (u.incident != kNone || u.ending || specialistOf(u) != static_cast<int>(kind) || heldBack(u, inc.id)) continue;
        if (u.status != UnitStatus::Station && u.status != UnitStatus::Patrolling && u.status != UnitStatus::Returning) continue;
        if (u.status == UnitStatus::Station && !crewTogether(u)) continue;
        const Agency& ag = at(w.agencies, u.agency);
        double x, y, h, penalty = 0;
        if (ag.id != lead.id) {
            const bool claimant = std::any_of(claims.begin(), claims.end(), [&](const auto& c) { return c.agency == ag.id; });
            if (!mayAssist(inc, ag, cap, claimant)) continue;
            penalty = claimant ? 2 : 10 - 6 * at(lead.cooperation, ag.id);
        }
        vehiclePosition(at(w.vehicles, u.vehicle), x, y, h);
        const double worth =
            -(std::abs(x - at(w.nodes, inc.node).x) + std::abs(y - at(w.nodes, inc.node).y)) / 1000 - penalty + u.kit;
        if (worth > score) score = worth, best = u.id;
    }
    return best;
}

/// Whether there is still something for such a team to do.
bool Simulation::supportWanted(const Support& s) const {
    if (at(w.incidents, s.incident).status != IncidentStatus::OnScene &&
        at(w.incidents, s.incident).status != IncidentStatus::Reported)
        return false;
    const PoliceContact* k = s.contact >= 0 ? &at(w.society.contacts, s.contact) : nullptr;
    if (!k) // planned with them: they stay until it is over
        for (const auto& op : w.society.operations)
            if (op.incident == s.incident) return op.stage == OpStage::Travel || op.stage == OpStage::Encounter;
    // On the strength of the call alone, until it is clear what there is.
    const bool unclear = !k && w.now - s.asked < kGiveUpAfter &&
                         std::none_of(w.society.contacts.rbegin(), w.society.contacts.rend(),
                                      [&](const PoliceContact& c) { return c.incident == s.incident && c.standoff; });
    if (!k && (s.kind == Specialism::Negotiation || (s.kind == Specialism::Medical && unclear && s.by == kNone))) return unclear;
    if (s.kind == Specialism::Negotiation || s.kind == Specialism::Technical)
        return k && k->stage == ContactStage::Standoff && k->stance != Stance::Yielding;
    if (s.patient != kNone) return true;
    if (k && k->stage == ContactStage::Standoff && k->stance != Stance::Yielding) return true; // ready, should it go wrong
    double x = 0, y = 0, h;
    if (s.unit != kNone)
        vehiclePosition(at(w.vehicles, at(w.units, s.unit).vehicle), x, y, h);
    else
        x = at(w.nodes, at(w.incidents, s.incident).node).x, y = at(w.nodes, at(w.incidents, s.incident).node).y;
    return std::any_of(w.society.patients.rbegin(), w.society.patients.rend(), [&](const Patient& p) {
        if (p.unit != kNone && p.unit == s.unit && p.stage != CareStage::Over) return true;
        const Place& there = whereLies(p);
        return p.stage == CareStage::Waiting && std::hypot(there.x - x, there.y - y) < kReachOfTeam &&
               (s.kind == Specialism::Medical || underThreat(there));
    });
}

bool Simulation::supportNeeds(Id incident, Id unit) const {
    return std::any_of(w.society.supports.rbegin(), w.society.supports.rend(),
                       [&](const Support& s) { return s.incident == incident && s.unit == unit && open(s); });
}

void Simulation::supportEnds(Support& s, const std::string& outcome) {
    s.stage = SupportStage::Over;
    s.closed = w.now, s.outcome = outcome;
    s.up = false, s.patient = s.carrier = kNone;
    const Id unit = s.unit, incident = s.incident;
    if (unit == kNone || at(w.units, unit).incident != incident || engaged(unit)) return;
    Incident& inc = at(w.incidents, incident);
    if (inc.units.size() < 2 || !std::count(inc.units.begin(), inc.units.end(), unit)) return;
    inc.units.erase(std::remove(inc.units.begin(), inc.units.end(), unit), inc.units.end());
    releaseUnit(unit);
}

void Simulation::supportStep(Id id) {
    Support& s = at(w.society.supports, id);
    if (!open(s)) return;
    Incident& inc = at(w.incidents, s.incident);
    const char* name = kSpecialismNames[idx(s.kind)];
    if (s.contact == kNone)
        for (const auto& k : w.society.contacts)
            if (k.incident == s.incident && k.stage == ContactStage::Standoff) s.contact = k.id;
    if (s.stage == SupportStage::Asked) {
        if (inc.lead == kNone || !supportWanted(s)) return supportEnds(s, "no longer needed");
        const Agency& ag = at(w.agencies, inc.lead);
        const bool care = s.kind == Specialism::Medical || s.kind == Specialism::Rescue;
        if (!w.society.rng.chance(care ? 1.0 : 0.65 + 0.3 * effectOf(ag, Policy::Preparedness))) {
            s.stage = SupportStage::Refused, s.closed = w.now, s.outcome = "the duty officer saw no need";
            return;
        }
        s.stage = SupportStage::Waiting;
    }
    SimTime again = kLookAgain;
    if (s.stage == SupportStage::Waiting) {
        if (!supportWanted(s)) return supportEnds(s, "over before a team was free");
        if (const Id u = freeTeam(inc, s.kind); u != kNone) {
            s.stage = SupportStage::Coming, s.unit = u, s.agency = at(w.units, u).agency, s.sent = w.now;
            commit(inc, u);
            log(LogCategory::Incident, 1,
                "The " + at(w.agencies, s.agency).shortName + " sends its " + kSpecialismLabels[idx(s.kind)] + " team to " +
                    at(w.districts, inc.district).name + ".",
                s.agency, s.incident);
            again = 5;
        } else if (w.now - s.asked > kGiveUpAfter) {
            return supportEnds(s, "no team was free");
        }
    } else {
        const Unit& u = at(w.units, s.unit);
        if (u.incident != s.incident || u.crew.empty()) return supportEnds(s, s.helped ? "done" : "called away");
        if (s.stage == SupportStage::Coming) {
            again = 3;
            if (u.status == UnitStatus::OnScene) {
                s.stage = SupportStage::Working, s.arrived = w.now;
                double h;
                vehiclePosition(at(w.vehicles, u.vehicle), s.x, s.y, h);
                if (s.contact >= 0 && at(w.society.contacts, s.contact).stage == ContactStage::Standoff)
                    moment(at(w.society.contacts, s.contact), MomentKind::TeamHere, u.crew[0], false, false, name);
            } else if (!supportWanted(s)) {
                return supportEnds(s, "over before the team arrived");
            }
        }
        if (s.stage == SupportStage::Working) {
            again = 2;
            if (s.kind == Specialism::Technical) again = 1, flyOrRoll(s);
            if (s.kind == Specialism::Rescue) pickCasualty(s);
            if (s.kind == Specialism::Medical && !engaged(s.unit)) careFor(s.unit);
            if (!supportWanted(at(w.society.supports, id)) && !s.up) {
                static constexpr const char* did[] = {"the person listened to the negotiator", "treated people under protection",
                                                      "brought people out of danger", "kept the person in view"};
                return supportEnds(s, s.helped ? did[idx(s.kind)] : "stood by");
            }
        }
    }
    schedule(w.now + again, EventType::SupportStep, id);
}

/// A drone hovers near the person; a robot rolls through the door and along the ground floor. Both can be lost.
void Simulation::flyOrRoll(Support& s) {
    if (s.contact == kNone) return; // here before there is anybody to look at
    est::State& e = w.establishment;
    const PoliceContact& k = at(w.society.contacts, s.contact);
    const Unit& u = at(w.units, s.unit);
    double vx, vy, vh;
    vehiclePosition(at(w.vehicles, u.vehicle), vx, vy, vh);
    const bool wanted = supportWanted(s), indoors = k.building != kNone;
    if (!s.up) {
        if (!wanted || s.item != kNone) return; // one attempt with one device
        const est::Category kind = indoors ? est::Category::InspectionRobot : est::Category::ObservationDrone;
        if (!indoors && w.weather == Weather::Storm) return;
        for (Id p : u.crew)
            for (Id i : at(e.members, p).items)
                if (at(e.models, at(e.items, i).model).category == kind && at(e.items, i).status == est::ItemStatus::InService &&
                    at(e.items, i).condition > 0.2 && s.item == kNone)
                    s.item = i, s.carrier = p;
        if (s.item == kNone) return;
        s.up = true, s.x = vx, s.y = vy, s.z = 0, s.h = vh, s.building = kNone;
        return;
    }
    Place me{PlaceKind::Point, nodeOf(outdoors(at(w.civilians, k.civilian).body)), s.x, s.y, s.h};
    const auto fly = [&](double gx, double gy) { // over the roofs
        const double left = std::hypot(gx - s.x, gy - s.y), step = std::min(kFlies, left);
        if (left > 0.1) me.x += (gx - s.x) / left * step, me.y += (gy - s.y) / left * step;
    };
    est::Item& item = at(e.items, s.item);
    const bool robot = at(e.models, item.model).category == est::Category::InspectionRobot;
    item.condition = std::max(0.02, item.condition - 0.00004);
    const Place& them = at(w.civilians, k.civilian).body.at;
    if (!wanted) { // back to where it came from
        const double left = std::hypot(vx - s.x, vy - s.y);
        if (robot || left < 2) {
            s.up = false;
            return;
        }
        s.z = left < 12 ? std::max(0.0, s.z - 2) : s.z;
        me.heading = std::atan2(vy - me.y, vx - me.x);
        fly(vx, vy);
    } else if (!robot) {
        const double turn = static_cast<double>(w.now % 120) / 120 * 6.283185307179586;
        double gx = them.x + 8 * std::cos(turn), gy = them.y + 8 * std::sin(turn);
        if (!outside(gx, gy)) gx = them.x, gy = them.y; // not into a wall
        s.z = std::min(kHeight, s.z + 3);
        fly(gx, gy);
        me.heading = std::atan2(them.y - me.y, them.x - me.x);
        if (k.stance == Stance::Attacking && k.distant && w.society.rng.chance(0.01)) {
            item.condition = 0.08;
            item.history.push_back("Day " + std::to_string(w.now / kDay) + ": brought down during a standoff");
            s.up = false, s.outcome = "the drone was brought down";
            return;
        }
    } else if (s.building == kNone) {
        const Place door = doorstep(k.building);
        if (walkTo(me, door, kRolls) < 1.5) s.building = k.building;
    } else if (k.building == s.building && k.floor == 0 && std::hypot(them.x - me.x, them.y - me.y) > 3) {
        strideInside(s.building, 0, me, them.x, them.y, kRolls); // stairs are too much for it
    }
    s.x = me.x, s.y = me.y, s.h = me.heading;
    if (watches(s, k) && !s.helped) ++s.helped, ++w.society.stats.observed;
}

bool Simulation::watches(const Support& s, const PoliceContact& k) const {
    if (!s.up || s.stage != SupportStage::Working || s.contact != k.id || s.building != k.building) return false;
    if (k.building != kNone && k.floor != 0) return false;
    const Place& them = at(w.civilians, k.civilian).body.at;
    return std::hypot(them.x - s.x, them.y - s.y) < (k.building == kNone ? kEyes : 9);
}

/// Whether somebody at the scene is shown a picture of the person. It reaches those who lead and those who operate the device.
bool Simulation::seesThroughDevice(const PoliceContact& k, Id officer) const {
    if (officer != k.officer && officer != k.coordinator && officer != k.teamLead) return false;
    return std::any_of(w.society.supports.rbegin(), w.society.supports.rend(), [&](const Support& s) { return watches(s, k); });
}

/// The worst injured of those whom nobody can treat where they are.
void Simulation::pickCasualty(Support& s) {
    const Unit& u = at(w.units, s.unit);
    if (s.patient != kNone) {
        const Patient& p = at(w.society.patients, s.patient);
        if (p.stage != CareStage::Waiting || !std::count(u.crew.begin(), u.crew.end(), s.carrier) || inCare(s.carrier))
            s.patient = s.carrier = kNone;
        return;
    }
    double x, y, h;
    vehiclePosition(at(w.vehicles, u.vehicle), x, y, h);
    const Patient* worst = nullptr;
    for (const auto& p : w.society.patients) {
        if (p.stage != CareStage::Waiting || p.in.building != kNone || held(p.id) || (worst && worst->harm >= p.harm)) continue;
        const Place& there = whereLies(p);
        if (there.kind == PlaceKind::Point && std::hypot(there.x - x, there.y - y) < kReachOfTeam && underThreat(there))
            worst = &p;
    }
    if (!worst || u.crew.size() < 2 || inCare(u.crew[0])) return;
    s.patient = worst->id, s.carrier = u.crew[0];
    for (auto& b : w.society.beats) // they stop what they are doing
        if (b.unit == s.unit && b.chore != Chore::Return) b.there = true, b.until = w.now, b.chore = Chore::Look;
}

/// The nearest piece of pavement where an ambulance crew can take over.
Point2 Simulation::outOfDanger(const Place& from) const {
    Point2 best{from.x, from.y};
    double least = 1e18;
    for (Id id = 0; id < sizeOf(w.edges); ++id) {
        const Edge& e = at(w.edges, id);
        if (e.kind == RoadKind::Water) continue;
        const Node &a = at(w.nodes, e.from), &b = at(w.nodes, e.to);
        if (std::min(std::hypot(a.x - from.x, a.y - from.y), std::hypot(b.x - from.x, b.y - from.y)) > 200) continue;
        for (double along = 6; along < e.length - 6; along += 12) {
            const RoadSpot p = streetSpot(id, along, kFromKerb, true);
            const double way = std::hypot(p.x - from.x, p.y - from.y);
            if (way < least && !underThreat({PlaceKind::Point, e.from, p.x, p.y, 0}) && clearOfCars(p.x, p.y) &&
                outside(p.x, p.y))
                least = way, best = {p.x, p.y};
        }
    }
    return best;
}

/// What members of these teams do on foot. The next thing follows from what the team is at.
bool Simulation::supportChore(Beat& b) {
    const Unit& u = at(w.units, b.unit);
    if (u.incident == kNone) return false;
    Support* s = nullptr;
    for (auto& x : w.society.supports)
        if (x.unit == b.unit && x.incident == u.incident && x.stage == SupportStage::Working) s = &x;
    // Ambulance crews wait beside their vehicle too, for as long as somebody is dangerous there.
    const bool waits = at(w.vehicles, u.vehicle).kind == VehicleKind::Ambulance && underThreat(at(w.vehicles, u.vehicle).place);
    if (!standsBack(u) && !waits) return false;
    double x, y, h;
    vehiclePosition(at(w.vehicles, u.vehicle), x, y, h);
    const Place& me = at(w.people, b.person).body.at;
    const int member = static_cast<int>(std::find(u.crew.begin(), u.crew.end(), b.person) - u.crew.begin());
    const bool was = b.there;
    b.there = false, ++b.step;
    if (s && s->patient != kNone) {
        Patient& p = at(w.society.patients, s->patient);
        const Place there = whereLies(p);
        const double near = std::hypot(there.x - me.x, there.y - me.y);
        if (b.person == s->carrier) {
            if (b.chore == Chore::Carry && was && !underThreat(there)) { // handed over
                s->patient = s->carrier = kNone, ++s->helped, ++w.society.stats.rescued;
                const Id incident = p.incident;
                b.chore = Chore::Radio, b.goal = me, b.lasts = 6;
                for (Id unit : std::vector<Id>(at(w.incidents, incident).units))
                    if (at(w.units, unit).status == UnitStatus::OnScene) crewLooks(unit);
                return true;
            }
            if (near < 2 && was) {
                const Point2 to = outOfDanger(there);
                b.chore = Chore::Carry, b.goal = {PlaceKind::Point, there.id, to.x, to.y, me.heading};
                b.lasts = 2;
                return true;
            }
            const Point2 to = beside(there, std::atan2(me.y - there.y, me.x - there.x), 0.8);
            b.chore = Chore::Look, b.goal = {PlaceKind::Point, there.id, to.x, to.y, std::atan2(there.y - to.y, there.x - to.x)};
            b.lasts = 5;
            return true;
        }
        const Point2 to = beside(there, there.heading + 1.6, 1.6); // keeps close to them with a shield
        b.chore = Chore::Guard, b.goal = {PlaceKind::Point, there.id, to.x, to.y, me.heading};
        b.lasts = 3;
        return true;
    }
    const bool operates = s && s->up && b.person == s->carrier;
    const double side = member % 2 ? 1 : -1, back = -at(w.vehicles, u.vehicle).id % 2 ? 1.0 : 1.6;
    b.chore = operates ? Chore::Operate : b.step % 3 ? Chore::Guard : Chore::Radio;
    b.goal = {PlaceKind::Point, me.id, x - back * std::cos(h) - side * 1.9 * std::sin(h),
              y - back * std::sin(h) + side * 1.9 * std::cos(h), h + (operates ? 0 : side * 1.2)};
    b.lasts = operates ? 12 : 20;
    if (operates && was && std::hypot(b.goal.x - me.x, b.goal.y - me.y) < 3) b.goal.x = me.x, b.goal.y = me.y;
    return true;
}

/// When an incident ends, whatever was asked for ends with it.
void Simulation::supportsOver(Id incident) {
    for (auto& s : w.society.supports)
        if (s.incident == incident && open(s)) {
            s.stage = SupportStage::Over, s.closed = w.now, s.up = false, s.patient = s.carrier = kNone;
            if (s.outcome.empty()) s.outcome = s.helped ? "done when the incident ended" : "the incident ended";
        }
}

} // namespace metro
