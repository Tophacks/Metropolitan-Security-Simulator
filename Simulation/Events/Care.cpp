// SPDX-License-Identifier: Apache-2.0
// The injured and the ill: they wait where it happened, a crew treats them there, and an ambulance takes them to hospital in it.
// Waiting costs health, and some of what is lost does not come back.
#include "Establishment/Establishment.h"
#include "Institutions/Fleet.h"
#include "World/Identity.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr double kMinorHarm = 0.22; ///< up to this much harm is dealt with on the spot
} // namespace

Id Simulation::newPatient(Id civilian, double harm, Id incident) {
    Society& s = w.society;
    Civilian& c = at(w.civilians, civilian);
    if (!atLarge(c)) return kNone;
    Place here{PlaceKind::Point, c.node, 0, 0, 0};
    if (c.inside != kNone)
        here = doorstep(c.inside, 1.5);
    else
        here.id = c.mover != kNone ? at(w.movers, c.mover).node : nodeOf(c.body.at),
        bodyPosition(c.body, here.x, here.y, here.heading);
    if (!clearOfCars(here.x, here.y)) { // out of the car, or from between two of them
        const Point2 p = beside(here, here.heading + 1.5707963267949, 1.3);
        here.x = p.x, here.y = p.y;
    }
    const bool found = std::any_of(s.contacts.begin(), s.contacts.end(), [&](const PoliceContact& k) {
        return k.civilian == civilian && k.stage != ContactStage::Over && k.building != kNone;
    });
    const combat::Combatant* fights_ = combatant(4 * int64_t{civilian} + 1);
    if (!found && !(fights_ && fights_->at.building != kNone)) { // hurt in the street: not within a wall
        const Point2 p = freeGround(here.x, here.y);
        here.x = p.x, here.y = p.y;
        if (!fights_) here = freeSpot(here, c.body.at, 1.3); // nor on somebody else who lies there
    }
    if (soul(civilian).errand == Errand::Assemble) assemblyLost(soul(civilian).task, civilian);
    stepOut(c, here);
    soul(civilian).errand = Errand::None, soul(civilian).task = kNone;
    c.state = CivilianState::AwaitingCare;
    c.body.health = std::min(c.body.health, std::max(0.05, 1 - harm));
    ++c.injuries;
    ++w.today.casualties;
    Patient p;
    p.id = sizeOf(s.patients);
    p.civilian = civilian;
    p.incident = incident;
    p.harm = clamp01(harm);
    p.t = p.since = w.now;
    for (const auto& k : s.contacts)
        if (k.civilian == civilian && k.stage != ContactStage::Over && k.building != kNone)
            p.in.building = k.building, p.in.floor = p.in.from = k.floor;
    if (fights_ && fights_->at.building != kNone)
        p.in.building = fights_->at.building, p.in.floor = p.in.from = fights_->at.floor;
    s.patients.push_back(p);
    // Where no ambulance is on its way anyway, somebody calls one.
    bool medical = false;
    if (incident != kNone) {
        ++at(w.incidents, incident).casualties;
        for (const auto& n : def(at(w.incidents, incident)).needs)
            medical |= n.capability == kCapabilityNames[idx(Capability::Medical)];
    }
    if (!medical) {
        const Id type = typeIndex("medical_emergency");
        const Call before = call_;
        call_ = {};
        call_.active = true;
        call_.place = here;
        call_.patient = p.id;
        const Id called = createIncident(type, at(w.nodes, here.id).district, harm, incident);
        call_ = before;
        at(s.patients, p.id).incident = called;
        ++at(w.incidents, called).casualties;
    }
    callRescuers(at(s.patients, p.id));
    return p.id;
}

/// An officer who cannot go on lies where it happened, until an ambulance crew takes them to hospital like everybody else.
void Simulation::officerDown(Id officer, double harm, Id incident) {
    Society& s = w.society;
    Body& b = at(w.people, officer).body;
    if (harm < 0.12 || inCare(officer)) return;
    if (b.at.kind != PlaceKind::Point) {
        double x, y, h;
        bodyPosition(b, x, y, h);
        b.at = {PlaceKind::Point, nodeOf(b.at), x, y, h};
    }
    Patient p;
    p.id = sizeOf(s.patients), p.officer = officer, p.incident = incident;
    p.harm = std::min(w.law.enabled ? 1.0 : 0.8, harm);
    p.t = p.since = w.now;
    const Place here = b.at;
    for (const auto& k : s.contacts)
        if (k.building != kNone && k.stage != ContactStage::Over && houseAt(here.x, here.y) == k.building &&
            std::any_of(k.views.begin(), k.views.end(), [&](const Impression& v) { return v.officer == officer; }))
            p.in.building = k.building, p.in.floor = p.in.from = k.floor;
    if (const auto* f = combatant(4 * int64_t{officer} + 2); f && f->at.building != kNone)
        p.in.building = f->at.building, p.in.floor = p.in.from = f->at.floor;
    s.patients.push_back(p);
    const Call before = call_;
    call_ = {};
    call_.active = true, call_.place = here, call_.patient = p.id;
    const Id called = createIncident(typeIndex("medical_emergency"), at(w.nodes, here.id).district, harm, incident);
    call_ = before;
    at(s.patients, p.id).incident = called;
    callRescuers(at(s.patients, p.id));
}

/// Lying in the street, on the way to hospital, or a patient there.
std::string Simulation::hurtInStreet(int64_t who, double harm) {
    if (!w.society.enabled) return "residents of this city have no care of their own";
    const Id id = static_cast<Id>(who / 4);
    const bool officer = who % 4 == 2;
    if (who < 0 || (!officer && who % 4 != 1) || id >= (officer ? sizeOf(w.people) : sizeOf(w.civilians)))
        return "unknown person";
    if (harm <= 0.12) return "too slight to record";
    const Body& b = officer ? at(w.people, id).body : at(w.civilians, id).body;
    const bool walks =
        b.mover != kNone && at(w.movers, b.mover).mode == TravelMode::Walk && w.now >= at(w.movers, b.mover).entered;
    if (!walks && (b.mover != kNone || b.at.kind != PlaceKind::Point)) return "they are not out in the open";
    // What becomes of the people in an encounter is decided there and nowhere else.
    if (combatant(who)) return "they are taking part in an engagement";
    for (const auto& k : w.society.contacts)
        if (k.stage != ContactStage::Over &&
            ((!officer && k.civilian == id) ||
             (officer && std::any_of(k.views.begin(), k.views.end(), [&](const Impression& v) { return v.officer == id; }))))
            return "they are taking part in an encounter";
    for (const auto& k : w.society.clashes)
        if (k.stage != ClashStage::Over && !officer &&
            std::any_of(k.fighters.begin(), k.fighters.end(), [&](const auto& f) { return f.civilian == id; }))
            return "they are taking part in an encounter";
    if (!officer) {
        const Civilian& c = at(w.civilians, id);
        if (!atLarge(c)) return "they are being looked after already";
        const std::string name = identityOf(c.body.look).name;
        if (newPatient(id, harm, kNone) == kNone) return "they are being looked after already";
        log(LogCategory::Incident, 1, name + " has been hurt in the street by somebody on foot or at the wheel.");
        return {};
    }
    if (at(w.people, id).status != PersonStatus::Active || inCare(id)) return "they are being looked after already";
    est::Establishment e(*this);
    Command blow; // the same report that other physics engines make, so that what they wear counts
    blow.type = static_cast<CommandType>(static_cast<int>(est::Directive::ReportImpact));
    blow.a = id, blow.b = 1, blow.x = harm;
    if (std::string problem = e.apply(blow); !problem.empty()) return problem;
    const double left = w.establishment.encounters.back().harm; // what protection let through
    if (at(w.people, id).status != PersonStatus::Active) officerDown(id, left, kNone);
    return {};
}

bool Simulation::inCare(Id officer) const {
    return std::any_of(w.society.patients.rbegin(), w.society.patients.rend(),
                       [&](const Patient& p) { return p.officer == officer && (p.stage != CareStage::Over || p.until > w.now); });
}

/// The others go on without somebody who is being cared for.
void Simulation::takenFromCrew(Id officer) {
    Person& p = at(w.people, officer);
    if (p.unit == kNone) return;
    const Id unit = p.unit;
    auto& crew = at(w.units, unit).crew;
    crew.erase(std::remove(crew.begin(), crew.end(), officer), crew.end());
    p.unit = kNone, p.onDuty = false, p.equipped = false;
    if (minds()) shiftEnd(officer);
}

bool Simulation::fitToGo(Id unit) {
    for (Id p : std::vector<Id>(at(w.units, unit).crew))
        if (inCare(p)) takenFromCrew(p);
    return !at(w.units, unit).crew.empty();
}

/// A medical crew at an incident takes the next person who waits there.
void Simulation::careFor(Id unit) {
    Society& s = w.society;
    const Unit& u = at(w.units, unit);
    if (u.incident == kNone || u.crew.empty() || engaged(unit)) return;
    Patient* next = nullptr;
    for (auto& p : s.patients)
        if (p.stage == CareStage::Waiting && (p.incident == u.incident || supportNear(u, p)) && (!next || p.harm > next->harm) &&
            !held(p.id)) {
            if (underThreat(whereLies(p)) && !mayGoIn(u, p)) { // they wait at a distance until somebody has ended it
                callRescuers(p);
                continue;
            }
            next = &p;
        }
    if (!next) return;
    if (underThreat(whereLies(*next))) {
        ++s.stats.tended;
        for (auto& x : s.supports)
            if (x.unit == unit && x.stage == SupportStage::Working) ++x.helped;
    }
    next->unit = unit;
    next->medic = u.crew[0];
    next->stage = CareStage::Reaching;
    next->since = w.now;
    next->until = w.now + 5 * kMinute;
    schedule(w.now + 1, EventType::CareStep, next->id);
}

int Simulation::waitingPatients(Id incident) const {
    int n = 0;
    for (const auto& p : w.society.patients) n += p.incident == incident && p.stage == CareStage::Waiting;
    return n;
}

/// Every five minutes for those who wait. Severe injuries get worse.
void Simulation::patientsWait(Id incident) {
    for (auto& p : w.society.patients) {
        if (p.incident != incident || p.stage != CareStage::Waiting) continue;
        p.harm = clamp01(p.harm + 0.012 * std::max(0.0, p.harm - 0.35));
        if (p.officer != kNone) {
            p.harm = std::min(p.harm, 0.85);
            continue;
        }
        at(w.civilians, p.civilian).body.health = std::max(0.05, 1 - p.harm);
        if (p.harm >= 0.995) lose(p);
    }
    if (!waitingPatients(incident)) {
        // With everybody treated or on the way to hospital, there is nothing left for a medical crew to do here.
        int known = 0, busy = 0;
        for (const auto& p : w.society.patients)
            if (p.incident == incident) ++known, busy += p.stage != CareStage::Over;
        Incident& done = at(w.incidents, incident);
        for (size_t i = 0; known && !busy && i < done.work.size(); ++i)
            if (def(done).needs[i].capability == kCapabilityNames[idx(Capability::Medical)]) done.work[i] = 0;
        return;
    }
    for (Id u : std::vector<Id>(at(w.incidents, incident).units))
        if (at(w.units, u).status == UnitStatus::OnScene) crewLooks(u);
    Incident& inc = at(w.incidents, incident);
    const auto& needs = def(inc).needs;
    for (size_t i = 0; i < needs.size() && i < inc.work.size(); ++i)
        if (needs[i].capability == kCapabilityNames[idx(Capability::Medical)]) inc.work[i] = std::max(inc.work[i], 12.0);
}

void Simulation::careStep(Id id) {
    Society& s = w.society;
    Rng& r = s.rng;
    Patient& p = at(s.patients, id);
    if (p.stage == CareStage::Over || p.stage == CareStage::Waiting || p.stage == CareStage::Riding) return;
    const Unit& u = at(w.units, p.unit);
    Civilian* c = p.officer != kNone ? nullptr : &at(w.civilians, p.civilian);
    Body& body = c ? c->body : at(w.people, p.officer).body;
    if (u.crew.empty() || u.status != UnitStatus::OnScene) {
        p.stage = CareStage::Waiting, p.unit = kNone;
        return;
    }
    if (std::find(u.crew.begin(), u.crew.end(), p.medic) == u.crew.end()) p.medic = u.crew[0];
    Person& m = at(w.people, p.medic);
    Place &them = body.at, &me = m.body.at;
    double vx, vy, vh;
    vehiclePosition(at(w.vehicles, u.vehicle), vx, vy, vh);
    if (me.kind != PlaceKind::Point && !(p.in.building != kNone && me.is(PlaceKind::Building, p.in.building)))
        me = {PlaceKind::Point, them.id, vx + 2 * std::sin(vh), vy - 2 * std::cos(vh), vh};
    if (me.kind == PlaceKind::Point) me.id = them.id;
    Place* other = nullptr;
    for (Id x : u.crew)
        if (x != p.medic && at(w.people, x).body.at.kind == PlaceKind::Point && !other)
            other = &at(w.people, x).body.at, other->id = them.id;
    SimTime again = 1;
    bool slow = false; // the second one is still on the way
    switch (p.stage) {
    case CareStage::Reaching: {
        if (p.in.building != kNone) {
            for (Id x : u.crew)
                if (x != p.medic) reachInside(p, x, -1);
            if (!reachInside(p, p.medic, 1) && w.now < p.until + 15 * kMinute) break; // still on the stairs
            p.stage = CareStage::Treating;
            p.reached = p.since = w.now;
            if (!c) takenFromCrew(p.officer);
            p.until = w.now + static_cast<SimTime>(r.range(150, 300) + 500 * p.harm);
            break;
        }
        const Point2 near = beside(them, 0, 0.7), far = beside(them, 2.72, 1.0);
        const auto go = [&](Place& who, const Point2& spot, double pace) { // by the streets when a house is in between
            Place goal = them;
            goal.x = spot.x, goal.y = spot.y;
            return walkTo(who, goal, pace);
        };
        if (other) go(*other, far, 1.7);
        const double enough = outside(near.x, near.y) ? 0.1 : 2.5; // against a wall: from the free side
        if (const double left = go(me, near, 1.8); left > enough && w.now < p.until + (left > 3 ? 15 * kMinute : 0)) break;
        me.heading = std::atan2(them.y - me.y, them.x - me.x);
        p.stage = CareStage::Treating;
        p.reached = p.since = w.now;
        if (!c) takenFromCrew(p.officer);
        p.until = w.now + static_cast<SimTime>(r.range(150, 300) + 500 * p.harm);
        break;
    }
    case CareStage::Treating: {
        if (p.in.building != kNone) {
            for (Id x : u.crew)
                if (x != p.medic) slow |= !reachInside(p, x, -1);
        } else if (other) {
            if (const Point2 far = beside(them, 2.72, 1.0); std::hypot(other->x - far.x, other->y - far.y) > 0.1)
                stride(*other, far.x, far.y, 1.7), again = 1, slow = true;
            other->heading = std::atan2(them.y - other->y, them.x - other->x);
        }
        if (w.now < p.until) {
            if (!slow) again = std::min<SimTime>(10, p.until - w.now);
            break;
        }
        if ((c || w.law.enabled) && p.harm > 0.86 && r.chance(std::min(0.85, 4 * (p.harm - 0.86) * (1.4 - m.skill))))
            return c ? lose(p) : loseOfficer(p);
        ++s.stats.treated;
        p.harm = std::max(0.05, p.harm - 0.08 - 0.12 * m.skill);
        if (c) {
            c->body.health = 1 - p.harm;
            recallPerson(p.civilian, RecallKind::Treated, p.medic, 0.5);
            c->trust = clamp01(c->trust + 0.02);
        }
        if (p.harm < kMinorHarm) {
            p.stage = CareStage::Over;
            p.outcome = "treated at the scene";
            p.until = w.now;
            const Id unit = p.unit;
            if (p.in.building != kNone && c) them = doorstep(p.in.building); // may go in again, where they live
            if (c)
                c->state = CivilianState::Errand, goHome(p.civilian);
            else
                officerMoves(p.officer);
            if (at(w.units, unit).incident != kNone) careFor(unit);
            if (!engaged(unit)) crewFree(unit);
            return;
        }
        p.stage = CareStage::Loading;
        p.since = w.now;
        airliftFor(p);
        p.until = w.now + (carrierOf(id) || isAircraft(at(w.vehicles, u.vehicle).kind) ? 12 : 6) * kMinute;
        if (p.in.building != kNone)
            interior(p.in.building).toPlan(them.x, them.y, p.in.p, p.in.q), p.in.at = w.now, p.in.from = p.in.floor;
        break;
    }
    case CareStage::Loading: { // carried to the back of the ambulance
        if (p.in.building != kNone) {
            const Id house = p.in.building;
            if (other ? goOut(p.in, {&me, &them, other}) : goOut(p.in, {&me, &them})) break;
            me = doorstep(house, 0.9), them = doorstep(house);
            if (other) *other = doorstep(house, -0.9);
        }
        // To the back of the ambulance, or along the streets to the door of a helicopter that had to land further away.
        const Aircraft* air = w.aviation.enabled ? carrierOf(id) : nullptr;
        if (!air && isAircraft(at(w.vehicles, u.vehicle).kind)) air = aircraftOf(u.vehicle);
        double left;
        if (air) {
            const DoorPlace door = vehicleDoor(at(w.vehicles, air->vehicle).kind, 3);
            const double c_ = std::cos(air->body.yaw), s_ = std::sin(air->body.yaw);
            left = walkTo(
                them,
                {PlaceKind::Point, them.id, air->body.x + door.x * c_ - door.y * s_, air->body.y + door.x * s_ + door.y * c_, 0},
                1.5);
        } else {
            left = walkTo(them, {PlaceKind::Point, them.id, vx - 3.6 * std::cos(vh), vy - 3.6 * std::sin(vh), vh}, 0.9);
        }
        me.x = them.x + 0.9 * std::cos(them.heading), me.y = them.y + 0.9 * std::sin(them.heading), me.heading = them.heading;
        if (other)
            other->x = them.x - 0.9 * std::cos(them.heading), other->y = them.y - 0.9 * std::sin(them.heading),
            other->heading = them.heading;
        if (left > 0.2 && w.now < p.until) break;
        const Id hospital = nearestHospital(them.id);
        if (hospital == kNone) return admit(p);
        const Id vehicle = air ? air->vehicle : u.vehicle, before = p.unit;
        them = {PlaceKind::Vehicle, vehicle};
        const int64_t who = c ? 4 * int64_t{p.civilian} + 1 : 4 * int64_t{p.officer} + 2;
        throughDoor(who, vehicle, seatOf(vehicle, who), false);
        p.stage = CareStage::Riding;
        p.since = w.now;
        p.unit = at(w.vehicles, vehicle).unit;
        if (air) ++w.aviation.stats.airlifts;
        carryAway(p.unit, hospital);
        if (before != at(s.patients, id).unit) { // the ambulance crew is free again
            if (at(w.units, before).incident != kNone) careFor(before);
            if (!engaged(before)) crewFree(before);
        }
        return;
    }
    default:
        return;
    }
    schedule(w.now + again, EventType::CareStep, id);
}

void Simulation::admit(Patient& p) {
    if (p.officer != kNone) { // a few days on a ward; the rest of the time to recover is spent at home
        Body& b = at(w.people, p.officer).body;
        takenFromCrew(p.officer);
        p.stage = CareStage::Over;
        p.outcome = "admitted to hospital";
        p.until = w.now + static_cast<SimTime>((0.4 + 6 * p.harm) * kDay);
        if (const Id hospital = nearestHospital(nodeOf(b.at)); hospital != kNone) b.at = {PlaceKind::Building, hospital};
        ++w.society.stats.admitted;
        schedule(p.until, EventType::OfficerMoves, p.officer);
        return;
    }
    Civilian& c = at(w.civilians, p.civilian);
    p.stage = CareStage::Over;
    p.until = w.now;
    if (c.state == CivilianState::Deceased) return;
    const Id hospital = nearestHospital(nodeOf(c.body.at));
    if (hospital != kNone) {
        c.body.at = {PlaceKind::Building, hospital};
        c.node = at(w.buildings, hospital).node;
        civilianEnter(c, hospital);
    }
    c.state = CivilianState::Hospital;
    p.outcome = "admitted to hospital";
    ++w.society.stats.admitted;
    Character& s = soul(p.civilian);
    s.scar = std::min(0.55, s.scar + 0.35 * std::max(0.0, p.harm - 0.4));
    for (auto& k : w.regional.collisions)
        if (k.driver == p.civilian && !k.admitted) k.admitted = true, k.treated = w.now, k.medicalResponse = p.reached > 0;
    schedule(w.now + static_cast<SimTime>((0.4 + 11 * p.harm) * kDay), EventType::CivilianRecovered, p.civilian);
}

/// A death. The person's place in the city stays empty, and those who knew them carry it.
void Simulation::lose(Patient& p) {
    Civilian& c = at(w.civilians, p.civilian);
    const Id unit = p.unit, incident = p.incident;
    p.stage = CareStage::Over;
    p.outcome = "died";
    ++w.society.stats.deaths;
    ++c.chain;
    civilianLeave(c);
    c.state = CivilianState::Deceased;
    c.body.at = {};
    c.body.health = 0;
    for (const auto& t : soul(p.civilian).ties)
        if (t.close > 0) {
            recallPerson(t.other, RecallKind::Loss, p.civilian, 0.5 + 0.5 * t.close);
            soul(t.other).joy *= 0.5;
        }
    homicide(p.civilian);
    memberLost(p.civilian);
    District& d = at(w.districts, at(w.incidents, incident).district);
    d.confidence = clamp01(d.confidence - 0.004);
    log(LogCategory::Population, 2, identityOf(c.body.look).name + " has died after an emergency in " + d.name + ".", kNone,
        incident);
    if (unit != kNone && !engaged(unit)) crewFree(unit);
}

/// An officer dies in service. The place in the agency is vacant until somebody has been recruited and trained, and colleagues
/// carry it.
void Simulation::loseOfficer(Patient& p) {
    Person& q = at(w.people, p.officer);
    Agency& ag = at(w.agencies, q.agency);
    const Id unit = p.unit, incident = p.incident;
    p.stage = CareStage::Over, p.outcome = "died", p.until = w.now;
    ++w.society.stats.deaths, ++w.society.stats.officersLost;
    if (q.official != kNone) {
        for (int k = 0; k < sizeOf(ag.positions); ++k)
            if (at(ag.positions, k).holder == q.official) vacate(ag, k, "died in service");
        at(w.officials, q.official).available = false;
    }
    takenFromCrew(q.id);
    q.status = PersonStatus::Deceased;
    leaveService(q);
    abandonJourney(q.body);
    q.body.at = {}, q.body.health = 0;
    ++ag.stats.left, ++ag.monthStats.left;
    for (auto& x : w.people)
        if (x.agency == ag.id && x.status < PersonStatus::Retired) {
            x.morale = clamp01(x.morale - 0.04);
            if (minds()) mind(x.id).stress = clamp01(mind(x.id).stress + 0.05);
        }
    District& d = at(w.districts, at(w.incidents, incident).district);
    d.confidence = clamp01(d.confidence - 0.006);
    w.society.cabinet = clamp01(w.society.cabinet - 0.01);
    log(LogCategory::Agency, 3, q.name + " of the " + ag.shortName + " has died of injuries suffered on duty in " + d.name + ".",
        ag.id, incident);
    if (unit != kNone && !engaged(unit)) crewFree(unit);
}

/// Everybody who still waits when an incident ends is brought to hospital by others.
void Simulation::patientsLeft(Id incident) {
    for (auto& p : w.society.patients)
        if (p.incident == incident && p.stage == CareStage::Waiting) admit(p);
}

/// A sudden illness strikes somebody, more often the old and those who are not well.
Id Simulation::fallsIll(Id district) {
    Rng& r = w.society.rng;
    Id found = kNone;
    double total = 0;
    for (const auto& c : w.civilians) {
        if (!idle(c)) continue;
        const int age = identityOf(c.body.look).age;
        const double weight = (age > 60   ? 4
                               : age > 45 ? 1.8
                                          : 1) *
                              (1 + 3 * soul(c.id).scar) * (at(w.nodes, c.node).district == district ? 6 : 0.05);
        total += weight;
        if (r.uniform() * total < weight) found = c.id;
    }
    return found;
}

} // namespace metro
