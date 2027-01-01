// SPDX-License-Identifier: Apache-2.0
// Police and residents: conversations, lawful detention, the way to the station, cases built from clues, custody and what the
// court says in the end. The police act on what they believe. Means are abstract levels, chosen as the least that seems enough;
// whether they were proportionate is judged afterwards against what the person really did.
#include "Establishment/Establishment.h"
#include "Institutions/Fleet.h"
#include "World/Identity.h"
#include "World/Simulation.h"
#include "World/Street.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr SimTime kSearch = 4 * kMinute; ///< a crew looks no longer for somebody who ran
} // namespace

// --- Contacts -----------------------------------------------------------------------------------------------------------------

/// Around a house where an arrest is planned, until somebody comes out of it.
bool Simulation::atDoor(Id unit) const {
    for (const auto& o : w.society.operations)
        if (o.stage == OpStage::Encounter && o.contact == kNone && o.incident != kNone &&
            at(w.units, unit).incident == o.incident && at(w.units, unit).status == UnitStatus::OnScene)
            return true;
    return false;
}

bool Simulation::engaged(Id unit, bool battles) const {
    if (w.aviation.enabled) // somebody is being carried to the helicopter
        if (const Aircraft* a = aircraftOf(at(w.units, unit).vehicle); a && a->patient != kNone && carrierOf(a->patient))
            return true;
    if (const Engagement* e = battles ? engagementNow() : nullptr; e && e->fighting)
        for (const auto& q : e->battle.squads)
            if (q.host == unit) return true;
    for (const auto& c : w.society.contacts)
        if (c.stage != ContactStage::Over && (c.unit == unit || std::count(c.helpers.begin(), c.helpers.end(), unit)))
            return true;
    for (const auto& p : w.society.patients)
        if (p.unit == unit && p.stage != CareStage::Over && p.stage != CareStage::Waiting) return true;
    return false;
}

/// Takes part in a standoff, which says where they go.
bool Simulation::facesSomebody(Id person) const {
    return std::any_of(w.society.contacts.begin(), w.society.contacts.end(), [&](const PoliceContact& c) {
        return c.stage == ContactStage::Standoff &&
               std::any_of(c.views.begin(), c.views.end(), [&](const Impression& v) { return v.officer == person; });
    });
}

bool Simulation::inContact(Id civilian) const {
    for (const auto& c : w.society.contacts)
        if (c.civilian == civilian && c.stage != ContactStage::Over) return true;
    return false;
}

/// The crew has nobody with them any more. If their incident ended in the meantime, they are free now.
void Simulation::crewFree(Id unit) {
    auto& waiting = w.society.releaseAfter;
    const auto found = std::find(waiting.begin(), waiting.end(), unit);
    const Unit& u = at(w.units, unit);
    if (found != waiting.end()) {
        waiting.erase(found);
        if (u.status != UnitStatus::OffDuty) releaseUnit(unit);
    } else if (u.status == UnitStatus::Transporting) {
        releaseUnit(unit);
    }
}

Id Simulation::startContact(Id unit, Id civilian, Purpose purpose, Id incident, Id offence, Id file) {
    Society& s = w.society;
    const Unit& u = at(w.units, unit);
    Civilian& c = at(w.civilians, civilian);
    if (purpose == Purpose::Arrest && w.law.enabled && !section("arrest_powers", "", &at(w.agencies, u.agency))) return kNone;
    if (u.crew.empty() || engaged(unit) || !atLarge(c) || at(w.people, u.crew[0]).status != PersonStatus::Active) return kNone;
    for (const auto& k : s.contacts)
        if (k.civilian == civilian && k.stage != ContactStage::Over) return kNone;
    Place here = c.body.at;
    if (c.mover != kNone) {
        here = {PlaceKind::Point, at(w.movers, c.mover).node, 0, 0, 0};
        bodyPosition(c.body, here.x, here.y, here.heading);
    } else if (c.inside != kNone) {
        here = doorstep(c.inside);
    } else if (here.kind != PlaceKind::Point) {
        const Id node = nodeOf(here);
        bodyPosition(c.body, here.x, here.y, here.heading);
        here.kind = PlaceKind::Point, here.id = node;
    }
    const Point2 free = freeGround(here.x, here.y);
    here.x = free.x, here.y = free.y;
    const Errand errand = soul(civilian).errand;
    const Id task = soul(civilian).task;
    for (int n = 0; n < 24 && !roomAt(here.x, here.y, c.body.at, 0.55); ++n) { // a step aside where others stand
        const double turn = here.heading + 0.7853981633974483 * n, reach = 0.8 + 0.6 * (n / 8);
        if (const double x = here.x + reach * std::cos(turn), y = here.y + reach * std::sin(turn);
            outside(x, y) && roomAt(x, y, c.body.at, 0.55))
            here.x = x, here.y = y;
    }
    stepOut(c, here);
    soul(civilian).errand = errand == Errand::Assemble ? errand : Errand::Flee;
    soul(civilian).task = errand == Errand::Assemble ? task : kNone;
    PoliceContact k;
    k.id = sizeOf(s.contacts);
    k.unit = unit;
    k.officer = u.crew[0];
    k.civilian = civilian;
    k.incident = incident;
    k.offence = offence;
    k.file = file;
    k.purpose = purpose;
    k.started = k.since = w.now;
    if (purpose != Purpose::Interview) {
        const Character& p = soul(civilian);
        const double chance = s.rng.uniform(), temper = s.rng.normal(0, 0.1);
        const auto& ops = w.campaign.missions; // in Operations Mode the warrant is for somebody who is armed more often than not
        const bool sought = !ops.empty() && ops.back().stage != MissionStage::Over && ops.back().operation != kNone &&
                            ops.back().suspect == civilian && s.rng.chance(0.55 + 0.4 * ops.back().level);
        const bool planned =
            sought || (offence != kNone && at(s.offences, offence).severity > 0.6 &&
                       (at(s.offences, offence).kind == OffenceKind::Robbery || at(s.offences, offence).reprisal));
        const int arms = p.network == kNone ? 0 : at(w.regional.networks, p.network).arms; // what the group has got hold of
        const double more = w.scenario.tuning.frequency().weapons * (0.4 + p.impulse) * (1.2 - p.conscience);
        k.carries = planned || chance < 0.12 * p.impulse * (1.2 - p.conscience) + 0.03 * std::min(5, arms) + more
                        ? Carries::Weapon
                    : chance > 0.55 ? Carries::Harmless
                                    : Carries::Nothing;
        k.nerve = clamp01(0.3 + 0.35 * p.impulse + 0.3 * p.anger + 0.15 * (1 - c.trust) - 0.2 * p.conscience + temper);
        if (k.carries == Carries::Weapon) {
            const double kind = s.rng.uniform();
            k.distant = kind < (planned ? 0.45 : 0.25);
            k.tries = 2 * s.rng.between(1, 4);
            if (k.distant) firearm(4 * int64_t{civilian} + 1, kNone);
        }
    }
    s.contacts.push_back(k);
    ++s.stats.contacts;
    // The crew gets out where the vehicle stands.
    schedule(w.now + 1, EventType::ContactStep, k.id);
    return k.id;
}

void Simulation::endContact(PoliceContact& k, const std::string& outcome) {
    k.stage = ContactStage::Over;
    k.until = w.now;
    k.outcome = outcome;
    leaveHouse(k);
    for (const auto& v : k.views)
        if (!v.hurt) holster(4 * int64_t{v.officer} + 2, k.id, 4 * int64_t{k.civilian} + 1);
    holster(4 * int64_t{k.civilian} + 1, k.id, 4 * int64_t{k.officer} + 2);
    reviewDischarges(k);
    if (w.law.enabled)
        for (const auto& v : k.views)
            if (v.hurt && inCare(v.officer)) takenFromCrew(v.officer); // an ambulance is coming for them
    std::vector<Id> free = std::move(k.helpers);                       // `k` may move while they are released
    free.push_back(k.unit);
    k.helpers.clear();
    k.views.clear();
    for (Id unit : free) crewFree(unit);
}

void Simulation::contactStep(Id id) {
    Society& s = w.society;
    Rng& r = s.rng;
    PoliceContact& k = at(s.contacts, id);
    if (k.stage == ContactStage::Over || k.stage == ContactStage::Transport) return;
    if (k.stage == ContactStage::Aid) return aidStep(k);
    const Unit& u = at(w.units, k.unit);
    Civilian& c = at(w.civilians, k.civilian);
    Character& p = soul(k.civilian);
    const auto homeward = [&](const char* outcome) {
        const Id person = k.civilian;
        const bool crowd = soul(person).errand == Errand::Assemble;
        endContact(k, outcome);
        if (!crowd) goHome(person);
    };
    if (u.crew.empty() || u.status != UnitStatus::OnScene || !atLarge(c)) return homeward("broken off");
    if (k.stage == ContactStage::Standoff) return standoffStep(k);
    if (std::find(u.crew.begin(), u.crew.end(), k.officer) == u.crew.end()) k.officer = u.crew[0];
    Person& q = at(w.people, k.officer);
    const Vehicle& v = at(w.vehicles, u.vehicle);
    Place &me = q.body.at, &them = c.body.at;
    if (k.building == kNone && comesOut(k.officer)) return schedule(w.now + 1, EventType::ContactStep, id);
    if (me.kind != PlaceKind::Point) { // the station yard: the crew walks out of the door
        double x, y, h;
        bodyPosition(q.body, x, y, h);
        me = {PlaceKind::Point, them.id, x, y, h};
    }
    me.id = them.id;
    if (k.building != kNone && k.stage == ContactStage::Approach) {
        foundInside(k);
        return schedule(w.now + 1, EventType::ContactStep, id);
    }
    const Officer* mind_ = minds() ? &officer(k.officer) : nullptr;
    const double tact = mind_ ? 0.5 * mind_->skill(Craft::DeEscalation) + 0.5 * mind_->skill(Craft::Communication) : 0.5;
    const double judgement = mind_ ? mind_->skill(Craft::Judgement) : 0.5;
    const double restraint = effectOf(at(w.agencies, q.agency), Policy::ForceRestraint);
    const auto partner = [&](double behind) { // the second officer stays close, a little to the side
        if (u.crew.size() < 2) return;
        const Id second = u.crew[0] == k.officer ? u.crew[1] : u.crew[0];
        Place& b = at(w.people, second).body.at;
        if (b.kind != PlaceKind::Point || inCare(second)) return;
        b.id = me.id;
        const bool near = std::hypot(b.x - me.x, b.y - me.y) <= 2.2 && std::hypot(b.x - them.x, b.y - them.y) > 0.6;
        if (!near || (k.stage == ContactStage::Talk && !clearOfCars(b.x, b.y))) {
            Point2 goal{me.x - behind * std::cos(me.heading) - 1.1 * std::sin(me.heading),
                        me.y - behind * std::sin(me.heading) + 1.1 * std::cos(me.heading)};
            if (k.stage == ContactStage::Talk) // where no car stands
                for (const double turn : {0.0, 3.3, 0.6, 2.7, 1.2, 2.1, 1.65})
                    if (const Point2 spot{me.x + 1.4 * std::cos(me.heading + 1.65 + turn),
                                          me.y + 1.4 * std::sin(me.heading + 1.65 + turn)};
                        clearOfCars(spot.x, spot.y)) {
                        goal = spot;
                        break;
                    }
            if (k.building != kNone)
                strideInside(k.building, k.floor, b, goal.x, goal.y, 2.4);
            else
                stride(b, goal.x, goal.y, 2.4);
        } else
            b.heading = std::atan2(them.y - b.y, them.x - b.x);
    };
    const auto enterStage = [&](ContactStage next, SimTime length) { k.stage = next, k.since = w.now, k.until = w.now + length; };
    SimTime again = 1;
    // Before anybody lays a hand on anybody, the officers watch, and the person may reach for something.
    if (k.purpose != Purpose::Interview && k.stage <= ContactStage::Chase) {
        const double away = std::hypot(me.x - them.x, me.y - them.y), u1 = r.uniform();
        if (!k.shown && away < 16 && k.stance != Stance::Yielding) {
            if (k.carries == Carries::Weapon && u1 < 0.05 * k.nerve * (1.2 - tact))
                k.shown = true, k.stance = Stance::Holding;
            else if (k.carries == Carries::Harmless && u1 < 0.012)
                k.shown = true, k.stance = Stance::Uneasy;
            if (k.shown) moment(k, MomentKind::Show, k.officer, true);
        } else if (k.shown && k.carries == Carries::Harmless && u1 < 0.1) {
            k.shown = false;
        }
        // Somebody who has started to run runs for a while before they are made to stop and turn round.
        const bool chase = k.stage == ContactStage::Chase;
        if (perceive(k) && (!chase || (away < 20 && w.now - k.since >= 10))) {
            if (chase && k.stance == Stance::Leaving) k.stance = k.shown ? Stance::Holding : Stance::Uneasy;
            if (!k.standoff) {
                ++s.stats.standoffs;
                moment(k, MomentKind::Call, k.officer, false);
            }
            k.standoff = true;
            enterStage(ContactStage::Standoff, 0);
            schedule(w.now + 1, EventType::ContactStep, id);
            return;
        }
    }
    switch (k.stage) {
    case ContactStage::Approach: {
        const Point2 way = aroundCars(me, them);
        const bool direct = std::hypot(way.x - them.x, way.y - them.y) < 0.01;
        if (!direct) stride(me, way.x, way.y, 1.6);
        const double left = direct ? walkTo(me, them, 1.6) : std::hypot(me.x - them.x, me.y - them.y);
        partner(1.0);
        if (left < 1.3) {
            const double facing = std::atan2(me.y - them.y, me.x - them.x);
            them.heading = facing;
            for (const double turn : {0.0, 0.6, -0.6, 1.2, -1.2, 1.8, -1.8, 2.4, -2.4, 3.1})
                if (roomAt(them.x + 1.2 * std::cos(facing + turn), them.y + 1.2 * std::sin(facing + turn), me)) {
                    them.heading = facing + turn;
                    break;
                }
            me.x = them.x + 1.2 * std::cos(them.heading), me.y = them.y + 1.2 * std::sin(them.heading);
            me.heading = them.heading + 3.14159265358979;
            enterStage(ContactStage::Talk, k.purpose == Purpose::Interview ? r.between(60, 200) : r.between(35, 130));
        } else if (w.now - k.since > 10 * kMinute || std::hypot(me.x - v.place.x, me.y - v.place.y) > 190) {
            return homeward("not reached");
        }
        // Somebody with a reason to go sees them coming.
        else if (k.purpose == Purpose::Arrest && left < 14 && p.errand != Errand::Assemble) {
            const double bolt = 0.1 * clamp01(0.5 * p.impulse + 0.35 * (1 - c.trust) + 0.3 * (p.arrests > 0) - 0.35 * tact);
            if (r.chance(bolt)) {
                k.ran = true, enterStage(ContactStage::Chase, kSearch);
                moment(k, MomentKind::Flee, k.officer, true);
            }
        }
        break;
    }
    case ContactStage::Talk: {
        partner(1.0);
        if (w.now < k.until) {
            again = k.purpose == Purpose::Interview ? std::min<SimTime>(5, k.until - w.now) : 1;
            break;
        }
        if (k.purpose == Purpose::Interview) {
            if (Case* f = k.file == kNone ? nullptr : &at(s.cases, k.file)) hearWitness(*f, k.civilian);
            if (k.offence != kNone)
                for (auto& x : at(s.offences, k.offence).witnesses) x.heard |= x.civilian == k.civilian;
            c.trust = clamp01(c.trust + 0.03 * (tact - 0.35));
            p.fear *= 0.8;
            ++s.stats.accounts;
            if (k.incident != kNone) // knowing what happened saves the crews time
                for (double& left : at(w.incidents, k.incident).work) left *= 0.9;
            return homeward("heard as a witness");
        }
        k.resistance =
            clamp01(0.45 * p.impulse + 0.4 * p.anger + 0.25 * (1 - c.trust) + (k.purpose == Purpose::Arrest ? 0.14 : 0) -
                    0.5 * tact - 0.08 * (u.crew.size() > 1) + r.normal(0.02, 0.13));
        if (k.purpose == Purpose::Settle) {
            p.anger = clamp01(p.anger - 0.15 - 0.35 * tact);
            if (k.resistance < 0.42 || k.offence == kNone) { // somebody who has done nothing cannot be detained for it
                if (k.offence == kNone) return homeward("spoken with");
                ++s.stats.warnings;
                return homeward("calmed down after a word");
            }
            k.purpose = Purpose::Arrest; // the person goes on, and that is an offence of their own
        }
        if (k.resistance > 0.2 && p.errand != Errand::Assemble && r.chance(0.35 * p.impulse)) {
            k.ran = true;
            enterStage(ContactStage::Chase, kSearch);
            moment(k, MomentKind::Flee, k.officer, true);
        } else if (k.resistance > 0.3) {
            enterStage(ContactStage::Struggle, r.between(6, 24));
        } else {
            enterStage(ContactStage::Restrain, r.between(8, 16));
        }
        break;
    }
    case ContactStage::Chase: {
        // Along the pavement, away from the officer. Fitness decides, and so does the head start.
        const double fit = c.body.health * (identityOf(c.body.look).age > 50 ? 0.75 : 1);
        Id street = kNone;
        RoadFoot foot;
        for (Id e : at(w.nodes, them.id).edges)
            if (at(w.edges, e).kind != RoadKind::Water)
                if (const RoadFoot f = roadFoot(w, at(w.edges, e), them.x, them.y); f.away < foot.away - 1e-6)
                    foot = f, street = e;
        if (street != kNone) {
            const Edge& e = at(w.edges, street);
            const RoadSpot f = streetSpot(street, std::min(e.length, foot.along + 6), 1.2, true),
                           g = streetSpot(street, std::max(0.0, foot.along - 6), 1.2, true);
            const bool on = std::hypot(f.x - me.x, f.y - me.y) >= std::hypot(g.x - me.x, g.y - me.y);
            const bool end = on ? foot.along > e.length - 8 : foot.along < 8;
            if (end) them.id = on ? e.to : e.from; // on into the next street
            const RoadSpot& to = on ? f : g;
            stride(them, to.x, to.y, (3.6 + 2.2 * p.impulse) * fit);
        }
        const double gap = walkTo(me, them, (3.8 + 1.4 * q.skill) * (1 - 0.35 * q.fatigue));
        q.fatigue = std::min(1.0, q.fatigue + 0.0008);
        partner(2.5);
        if (gap < 1.0 && w.now - k.since > 3) {
            k.resistance = std::max(k.resistance, 0.35);
            enterStage(ContactStage::Struggle, r.between(5, 18));
        } else if (gap > 70 || w.now >= k.until || (gap > 15 && !inSight(me.x, me.y, them.x, them.y) && r.chance(0.08))) {
            ++s.stats.escaped;
            if (k.file != kNone) at(s.cases, k.file).next = w.now + 2 * kDay;
            return homeward("got away");
        }
        break;
    }
    case ContactStage::Struggle: {
        partner(0.6);
        stepToward(me, them.x, them.y, std::max(0.0, std::hypot(me.x - them.x, me.y - them.y) - 0.7));
        if ((w.now - k.since) % 4 == 1) // it goes back and forth
            moment(k, MomentKind::Grapple, k.officer, (w.now - k.since) / 4 % 2 == 1, k.resistance > 0.4);
        if (w.now < k.until) break;
        // What would be enough, and what the officer thinks is enough.
        const double need = k.resistance > 0.72 ? 2 : k.resistance > 0.3 ? 1 : 0;
        const double seems =
            k.resistance + 0.25 * (1 - judgement) + 0.12 * (mind_ ? mind_->stress : 0.3) - 0.22 * restraint + r.normal(0.05, 0.1);
        k.force = seems > 0.75 ? 2 : seems > 0.25 ? 1 : 0;
        // Anger can win over judgement; character and the fear of consequences hold most people back.
        const double pull = mind_ ? temptation(k.officer, 0.5 * k.resistance + 0.3 * mind_->stress) : 0;
        const bool wilful = k.force < 2 && r.chance(pull);
        k.force += wilful;
        if (k.force) ++s.stats.forceUsed;
        const double subject = k.force == 2 ? 0.45 : k.force == 1 ? 0.12 : 0.02;
        if (r.chance(subject)) {
            k.hurt = true;
            c.body.health = std::max(0.3, c.body.health - r.range(0.05, k.force == 2 ? 0.3 : 0.15));
            ++c.injuries;
            moment(k, MomentKind::Fall, k.officer, true, true);
        }
        k.disproportionate = k.force > need;
        s.stats.disproportionate += k.disproportionate; // the truth; what becomes known is another matter
        if (k.force)
            afterForce(k,
                       !k.disproportionate ? Nature::NoFault
                       : wilful            ? Nature::Deliberate
                                           : natureOfError(k.officer),
                       k.hurt ? 0.15 * k.force : 0);
        if (k.carries == Carries::Weapon &&
            r.chance(0.5 * k.resistance)) { // nobody saw it coming, or they thought too little of it
            if (std::none_of(k.views.begin(), k.views.end(), [](const Impression& i) { return i.armed > 0.5; }))
                ++s.stats.unnoticed;
            est::Establishment e(*this);
            const double left = r.range(0.1, 0.6) * (1 - 0.8 * e.protectionOf(k.officer));
            e.injured(k.officer, left, at(w.incidents, k.incident), u.crew.size() > 1);
        } else if (r.chance(0.1 * k.resistance))
            est::Establishment(*this).injured(k.officer, r.range(0.04, 0.3) * k.resistance, at(w.incidents, k.incident));
        enterStage(ContactStage::Restrain, r.between(8, 16));
        break;
    }
    case ContactStage::Restrain:
        me.x = them.x - 0.55 * std::cos(them.heading), me.y = them.y - 0.55 * std::sin(them.heading), me.heading = them.heading;
        partner(0.4);
        if (w.now < k.until) break;
        seize(k);
        k.carries = Carries::Nothing, k.shown = false, k.stance = Stance::Calm; // searched
        moment(k, MomentKind::Restrained, k.officer, false, true);
        ++s.stats.arrests;
        ++p.arrests;
        recallPerson(k.civilian, RecallKind::Arrested, kNone, 0.8);
        log(LogCategory::Incident, 0,
            q.name + " (" + at(w.agencies, q.agency).shortName + ") detains a person in " +
                at(w.districts, at(w.incidents, k.incident).district).name + (k.force ? " after resistance." : "."),
            q.agency, k.incident);
        if (k.wound > 0) { // a hospital comes before a cell
            const double harm = k.wound;
            k.wound = 0, k.hurt = true;
            enterStage(ContactStage::Aid, 45 * kMinute);
            moment(k, MomentKind::Aid, k.officer, false);
            newPatient(k.civilian, harm, k.incident);
            break;
        }
        enterStage(ContactStage::Escort, 10 * kMinute);
        break;
    case ContactStage::Escort: {
        if (k.building != kNone && leadOut(k)) break;
        double x, y, h;
        vehiclePosition(v, x, y, h);
        const double gx = x + 1.5 * std::sin(h), gy = y - 1.5 * std::cos(h);
        const double left = walkTo(them, {PlaceKind::Point, nodeOf(v.place), gx, gy, h}, 1.15); // round the houses if need be
        me.x = them.x - 0.45 * std::cos(them.heading) - 0.45 * std::sin(them.heading);
        me.y = them.y - 0.45 * std::sin(them.heading) + 0.45 * std::cos(them.heading);
        me.heading = them.heading;
        partner(1.2);
        if (left > 0.4 && w.now < k.until) break;
        // Into the car and to the nearest station of the agency that has cells.
        k.stage = ContactStage::Transport;
        k.since = w.now;
        moment(k, MomentKind::Board, k.officer, true, true);
        them = {PlaceKind::Vehicle, v.id};
        throughDoor(4 * int64_t{k.civilian} + 1, v.id, seatOf(v.id, 4 * int64_t{k.civilian} + 1), false);
        c.state = CivilianState::Custody;
        if (p.errand == Errand::Assemble) assemblyLost(p.task, k.civilian);
        p.errand = Errand::None, p.task = kNone;
        Id station = kNone;
        double nearest = 1e18;
        for (const auto& b : w.buildings) {
            if ((b.kind != BuildingKind::PoliceStation && b.kind != BuildingKind::PoliceHeadquarters) || b.condition < 0.3)
                continue;
            const double away = std::hypot(b.x - x, b.y - y) + (b.agency == q.agency ? 0 : 4000);
            if (away < nearest) nearest = away, station = b.id;
        }
        if (station == kNone) station = v.home;
        carryAway(k.unit, station);
        return;
    }
    default:
        return;
    }
    schedule(w.now + again, EventType::ContactStep, id);
}

/// Drives to a building with somebody in the back.
void Simulation::carryAway(Id unit, Id building) {
    Unit& u = at(w.units, unit);
    if (u.incident != kNone) { // others go on with the incident
        auto& units = at(w.incidents, u.incident).units;
        if (const auto it = std::find(units.begin(), units.end(), unit); it != units.end()) units.erase(it);
        workDone(at(w.incidents, u.incident), u);
        if (!std::count(w.society.releaseAfter.begin(), w.society.releaseAfter.end(), unit))
            w.society.releaseAfter.push_back(unit);
    }
    goal_ = building;
    sendUnit(unit, at(w.buildings, building).node, UnitStatus::Transporting);
    goal_ = kNone;
}

/// What a crew takes with it needs nobody else at the scene, unless more of the same is waiting there.
void Simulation::workDone(Incident& inc, const Unit& gone) {
    const auto& needs = def(inc).needs;
    for (size_t i = 0; i < needs.size() && i < inc.work.size(); ++i) {
        const auto cap = static_cast<Capability>(indexOfName(kCapabilityNames, needs[i].capability));
        const auto serves = [&](const Unit& u) {
            return provides(at(w.vehicles, u.vehicle).kind, cap) && at(w.agencies, u.agency).can[idx(cap)];
        };
        bool others = cap == Capability::Medical && waitingPatients(inc.id) > 0;
        for (Id u : inc.units) others |= serves(at(w.units, u));
        if (serves(gone) && !others) inc.work[i] = 0;
    }
}

/// The vehicle has arrived with a detained person or a patient.
void Simulation::delivered(Id unit) {
    for (auto& k : w.society.contacts) {
        if (k.unit != unit || k.stage != ContactStage::Transport) continue;
        Id station = kNone;
        double x, y, h, nearest = 1e18;
        vehiclePosition(at(w.vehicles, at(w.units, unit).vehicle), x, y, h);
        for (const auto& b : w.buildings)
            if (b.agency != kNone && std::hypot(b.x - x, b.y - y) < nearest)
                nearest = std::hypot(b.x - x, b.y - y), station = b.id;
        takeIn(k, station);
        return endContact(k, "taken to a station");
    }
    for (auto& p : w.society.patients)
        if (p.unit == unit && p.stage == CareStage::Riding) {
            admit(p);
            return crewFree(unit);
        }
    crewFree(unit);
}

/// The crew cannot go on, for whatever reason. Nobody is left behind.
void Simulation::dropTask(Id unit) {
    if (!w.society.enabled) return;
    auto& waiting = w.society.releaseAfter;
    waiting.erase(std::remove(waiting.begin(), waiting.end(), unit), waiting.end());
    for (auto& k : w.society.contacts) {
        if (k.unit != unit || k.stage == ContactStage::Over) continue;
        const bool held = k.stage == ContactStage::Transport;
        k.stage = ContactStage::Over;
        k.until = w.now;
        k.outcome = held ? "handed to another crew" : "broken off";
        if (held) {
            takeIn(k, at(w.vehicles, at(w.units, unit).vehicle).home);
        } else if (soul(k.civilian).errand != Errand::Assemble && atLarge(at(w.civilians, k.civilian))) {
            goHome(k.civilian);
        }
        k.helpers.clear();
    }
    for (auto& k : w.society.contacts) k.helpers.erase(std::remove(k.helpers.begin(), k.helpers.end(), unit), k.helpers.end());
    for (auto& p : w.society.patients)
        if (p.unit == unit && p.stage != CareStage::Over && p.stage != CareStage::Waiting) admit(p);
}

/// A crew arrives. Who is there that they should speak to?
void Simulation::crewLooks(Id unit) {
    Society& s = w.society;
    const Unit& u = at(w.units, unit);
    if (u.incident == kNone || u.crew.empty()) return;
    if (standsBack(u)) return;            // see Specialists.cpp
    if (engagementAt(u.incident)) return; // see Engagements.cpp
    const Id incident = u.incident;
    if (Operation* op = operationAt(incident); op && !provides(at(w.vehicles, u.vehicle).kind, Capability::Medical)) {
        if (op->stage == OpStage::Travel) schedule(w.now + 1, EventType::OperationStep, op->id);
        return;
    }
    if (provides(at(w.vehicles, u.vehicle).kind, Capability::Medical) && at(w.agencies, u.agency).can[idx(Capability::Medical)]) {
        careFor(unit);
        return;
    }
    if (!at(w.agencies, u.agency).can[idx(Capability::Patrol)] || engaged(unit)) return;
    if (const Clash* c = clashAt(incident); c && c->stage != ClashStage::Over) return; // see clashPoliced
    double x, y, h;
    vehiclePosition(at(w.vehicles, u.vehicle), x, y, h);
    const auto near = [&](Id civilian, double reach) {
        const Civilian& c = at(w.civilians, civilian);
        for (const auto& k : s.contacts) // nobody is stopped or asked twice about the same matter
            if (k.civilian == civilian && k.incident == incident) return false;
        if (!atLarge(c) || (c.mover != kNone && at(w.movers, c.mover).mode != TravelMode::Walk)) return false;
        double a, b, d;
        bodyPosition(c.body, a, b, d);
        return std::hypot(a - x, b - y) < reach;
    };
    for (auto& f : s.cases)
        if (f.operation == incident && f.stage == CaseStage::WarrantSought) {
            const Civilian& c = at(w.civilians, f.suspect);
            const bool home = c.state == CivilianState::Home && c.mover == kNone;
            if (home || near(f.suspect, 120)) {
                startContact(unit, f.suspect, Purpose::Arrest, incident, kNone, f.id);
            } else {
                f.stage = CaseStage::Open;
                f.next = w.now + kDay;
                for (double& left : at(w.incidents, incident).work) left = 0;
            }
            return;
        }
    for (auto& o : s.offences) {
        if (o.incident != incident) continue;
        if (o.kind == OffenceKind::FalseReport) { // nothing here
            for (double& left : at(w.incidents, incident).work) left = std::min(left, 5.0);
            return;
        }
        // Somebody who matches what the callers said, still in the street nearby.
        double described = 0;
        for (const auto& k : o.witnesses) described = std::max(described, k.heard ? k.certainty : 0);
        if (soul(o.offender).errand != Errand::None && near(o.offender, 260) &&
            (o.kind == OffenceKind::Disorder || s.rng.chance(0.25 + 0.6 * described))) {
            startContact(unit, o.offender, o.kind == OffenceKind::Disorder ? Purpose::Settle : Purpose::Arrest, incident, o.id);
            return;
        }
        for (const auto& k : o.witnesses)
            if (k.civilian != o.offender && near(k.civilian, 150) &&
                startContact(unit, k.civilian, Purpose::Interview, incident, o.id, caseOf(incident)) != kNone)
                return;
        break;
    }
    callerHeard(unit);
}

// --- Cases --------------------------------------------------------------------------------------------------------------------

Id Simulation::caseOf(Id incident) const {
    for (const auto& f : w.society.cases)
        if (f.incident == incident) return f.id;
    return kNone;
}

void Simulation::openFile(const Investigation& v) {
    Society& s = w.society;
    if (!s.enabled || v.accountability) return;
    bool offence = false;
    for (const auto& o : s.offences) offence |= o.incident == v.incident;
    if (!offence || caseOf(v.incident) != kNone) return;
    Case f;
    f.id = sizeOf(s.cases);
    f.investigation = v.id;
    f.incident = v.incident;
    f.agency = v.agency;
    s.cases.push_back(f);
    ++s.stats.opened;
    for (auto& o : s.offences) // what the crew heard at the scene is in the file from the start
        if (o.incident == v.incident)
            for (const auto& k : o.witnesses)
                if (k.heard) hearWitness(s.cases.back(), k.civilian);
}

double Simulation::weightOf(const Case& f, Id person) const {
    double open = 1, clears = 1;
    for (const auto& c : f.clues)
        if (c.points == person) (c.strength >= 0 ? open : clears) *= 1 - std::abs(c.strength);
    return (1 - open) * clears;
}

/// A person who looks much the same, whom a witness or a trace may point to by mistake.
Id Simulation::lookalike(Id person) {
    const Identity real = identityOf(at(w.civilians, person).body.look);
    Id found = kNone;
    for (int k = 0; k < 80; ++k) {
        const Id c = w.society.rng.index(sizeOf(w.civilians));
        if (c == person || at(w.civilians, c).state == CivilianState::Deceased) continue;
        const Identity i = identityOf(at(w.civilians, c).body.look);
        if (found == kNone || (i.build == real.build && std::abs(i.age - real.age) < 12)) found = c;
        if (i.build == real.build && std::abs(i.age - real.age) < 12) break;
    }
    return found;
}

void Simulation::hearWitness(Case& f, Id civilian) {
    Rng& r = w.society.rng;
    for (auto& o : w.society.offences) {
        if (o.incident != f.incident) continue;
        for (auto& k : o.witnesses) {
            if (k.civilian != civilian) continue;
            k.heard = true;
            const bool right = r.chance(0.3 + 0.7 * k.certainty);
            const Id who = right ? o.offender : lookalike(o.offender);
            if (who != kNone) f.clues.push_back({ClueKind::Witness, who, clamp01(0.12 + 0.55 * k.certainty), w.now});
        }
    }
}

/// A day of work on a case. `gain` is what the investigators achieved, 1 on an ordinary day. True once the case is closed.
bool Simulation::caseDay(Investigation& v, Id file, double gain) {
    Society& s = w.society;
    Rng& r = s.rng;
    Case& f = at(s.cases, file);
    f.agency = v.agency;
    if (f.stage == CaseStage::Charged || f.stage == CaseStage::Unsolved) return true;
    if (f.stage == CaseStage::Held || (f.stage == CaseStage::WarrantSought && !w.law.enabled)) return false;
    Offence* o = nullptr;
    for (auto& k : s.offences)
        if (k.incident == f.incident) o = &k;
    if (!o) return true;
    const Incident& inc = at(w.incidents, f.incident);
    caseHolder(v, f, *o);
    if (f.partner != kNone) gain *= 1.35;
    if (disrupted(v.agency)) gain *= 0.5;
    for (auto& k : o->witnesses)
        if (!k.heard && r.chance(0.4 * gain)) hearWitness(f, k.civilian);
    const auto have = [&](ClueKind k) {
        return std::count_if(f.clues.begin(), f.clues.end(), [&](const Clue& c) { return c.kind == k; });
    };
    const auto add = [&](ClueKind k, double strength, double right) {
        const Id who = r.chance(right) ? o->offender : lookalike(o->offender);
        if (who != kNone) f.clues.push_back({k, who, strength, w.now});
    };
    const double fresh = std::exp(-static_cast<double>(std::max<SimTime>(0, inc.reported - o->t)) / (8.0 * kHour));
    if (!have(ClueKind::Trace) && r.chance(0.16 * gain * fresh)) add(ClueKind::Trace, r.range(0.35, 0.75), 0.94);
    if (o->kind == OffenceKind::ShopTheft || o->kind == OffenceKind::Robbery || o->kind == OffenceKind::VehicleTheft)
        if (!have(ClueKind::Footage) && r.chance(0.12 * gain)) add(ClueKind::Footage, r.range(0.25, 0.6), 0.85);
    if (o->fatal) gain *= 1.4; // nobody works on anything else first
    if (o->kind == OffenceKind::Fraud || o->kind == OffenceKind::Extortion || o->kind == OffenceKind::Smuggling ||
        o->kind > OffenceKind::Disorder)
        if (have(ClueKind::Records) < 3 && r.chance(0.14 * gain)) add(ClueKind::Records, r.range(0.25, 0.5), 0.93);
    if (o->network != kNone)
        for (const auto& a : s.assessments)
            if (a.network == o->network && a.confidence > 0.4 && sharedWith(a, f) && !have(ClueKind::Intelligence) &&
                r.chance(0.15 * a.confidence * gain))
                add(ClueKind::Intelligence, 0.2 + 0.4 * a.confidence, 0.85);
    // Somebody who knows the offender may talk.
    if (have(ClueKind::Tip) < 2)
        for (const auto& t : soul(o->offender).ties)
            if (r.chance(0.02 * gain * at(w.civilians, t.other).trust * (1.2 - t.close) * soul(t.other).civic))
                add(ClueKind::Tip, r.range(0.2, 0.45), 1);

    if (f.stage == CaseStage::WarrantSought) return false; // what was learnt today may change the plan, see operationBriefing
    Id suspect = kNone;
    double best = 0;
    for (const auto& c : f.clues)
        if (const double x = weightOf(f, c.points); x > best) best = x, suspect = c.points;
    f.suspect = suspect;
    // How sure they must be depends on the chief and on what the work already presses.
    const Official* o_ = v.agency == kNone ? nullptr : chief(at(w.agencies, v.agency));
    const double sure = 0.42 + 0.25 * (o_ ? o_->integrity : 0.5);
    if (suspect != kNone && best >= sure && f.next <= w.now && atLarge(at(w.civilians, suspect)) && v.agency != kNone) {
        seekArrest(f);
        return false;
    }
    if (v.progress > 1.5 * v.effort + 4) {
        f.stage = CaseStage::Unsolved;
        ++s.stats.unsolved;
        return true;
    }
    return false;
}

/// An arrest is planned for a time when the person is likely to be at home.
void Simulation::seekArrest(Case& f) {
    const Id type = typeIndex("arrest_operation"), file = f.id;
    if (type == kNone) return;
    if (w.law.enabled) return applyForArrest(f);
    const Id home = at(w.civilians, f.suspect).home;
    const Id district = at(w.buildings, home).district;
    ++f.attempts;
    f.stage = CaseStage::WarrantSought;
    call_ = {};
    call_.active = true;
    call_.place = doorstep(home);
    call_.clock = (f.attempts % 2 ? 6 * kHour : 19 * kHour) + w.society.rng.between(0, 60) * kMinute;
    call_.agency = f.agency;
    const Id parent = f.incident;
    const Id operation = createIncident(type, district, 0.25, parent, streetInFront(at(w.buildings, home)), home);
    call_ = {};
    at(w.society.cases, file).operation = operation;
}

/// The operation is over. If nobody was detained, the investigators try again later.
void Simulation::operationOver(Id incident) {
    if (Operation* op = operationAt(incident)) {
        if (op->stage == OpStage::Searching)
            operationEnds(*op, op->result, "the crews leave");
        else
            operationEnds(*op, OpResult::BrokenOff, "broken off");
        return;
    }
    for (auto& f : w.society.cases)
        if (f.operation == incident && f.stage == CaseStage::WarrantSought) {
            f.stage = CaseStage::Open;
            f.next = w.now + kDay;
        }
}

// --- Custody ------------------------------------------------------------------------------------------------------------------

void Simulation::takeIn(const PoliceContact& k, Id building) {
    Society& s = w.society;
    Civilian& c = at(w.civilians, k.civilian);
    c.body.at = {PlaceKind::Building, building};
    c.node = at(w.buildings, building).node;
    civilianEnter(c, building);
    c.state = CivilianState::Custody;
    c.destination = kNone;
    Custody h;
    h.civilian = k.civilian;
    h.offence = k.offence;
    h.agency = at(w.people, k.officer).agency;
    h.building = building;
    h.since = w.now;
    h.until = w.now + s.rng.between(3 * 60, 9 * 60) * kMinute;
    h.until = std::min(h.until, w.now + static_cast<SimTime>(lawful("detention_hours", 24) * kHour));
    h.file = k.file;
    if (h.file == kNone) h.file = caseOf(k.incident);
    if (h.file == kNone) { // taken at the scene: the file starts with them
        openInvestigation(at(w.incidents, k.incident));
        h.file = caseOf(k.incident);
    }
    if (h.file != kNone) {
        Case& f = at(s.cases, h.file);
        f.stage = CaseStage::Held;
        f.suspect = k.civilian;
        if (k.file == kNone) f.clues.push_back({ClueKind::Witness, k.civilian, 0.45, w.now}); // seen near the place by the crew
    }
    s.custody.push_back(h);
    schedule(h.until, EventType::CustodyStep, sizeOf(s.custody) - 1);
}

void Simulation::custodyStep(Id id) {
    Society& s = w.society;
    Rng& r = s.rng;
    Custody& h = at(s.custody, id);
    if (h.stage == CustodyStage::Over || h.until > w.now) return;
    Character& p = soul(h.civilian);
    Civilian& c = at(w.civilians, h.civilian);
    const Offence* o = nullptr;
    if (h.file != kNone)
        for (const auto& k : s.offences)
            if (k.incident == at(s.cases, h.file).incident && (!o || o->offender != h.civilian)) o = &k;
    const bool did = o && o->offender == h.civilian; // the officers do not know this; it only shapes what the person says
    const auto leave = [&](const std::string& outcome) {
        const Id person = h.civilian;
        h.stage = CustodyStage::Over;
        h.outcome = outcome;
        at(w.civilians, person).state = CivilianState::Errand;
        goHome(person);
    };
    if (h.stage == CustodyStage::Held) {
        ++s.stats.contacts;
        double weight = 0, grounds = 0;
        if (h.file != kNone) {
            Case& f = at(s.cases, h.file);
            const double evidence = weightOf(f, h.civilian);
            grounds = evidence;
            // Whatever the person had to say, they have said once.
            const bool spoke = std::any_of(f.clues.begin(), f.clues.end(), [&](const Clue& k) {
                return k.points == h.civilian && k.t >= h.since && (k.kind == ClueKind::Statement || k.kind == ClueKind::Alibi);
            });
            if (spoke) {
            } else if (did && r.chance(0.2 + 0.35 * p.conscience + 0.35 * evidence))
                f.clues.push_back({ClueKind::Statement, h.civilian, 0.7, w.now});
            else if (!did && r.chance(0.82))
                f.clues.push_back({ClueKind::Alibi, h.civilian, -r.range(0.6, 0.95), w.now});
            weight = weightOf(f, h.civilian);
        }
        // Not enough to charge, too much to let go: the investigators want more time. The law gives them some of it.
        if (w.law.enabled && weight > 0.3 && weight < 0.62 && h.file != kNone) {
            const SimTime limit = h.since + static_cast<SimTime>(lawful("detention_hours", 24) * kHour);
            const Agency& ag = at(w.agencies, h.agency);
            const double wish = r.uniform();
            if (w.now < limit - kHour && wish < 0.7) {
                ++h.extended;
                h.until = std::min(limit, w.now + r.between(4, 9) * kHour);
                return schedule(h.until, EventType::CustodyStep, id);
            }
            const Id detective = at(w.investigations, at(s.cases, h.file).investigation).investigator;
            const double care = 0.5 * ag.culture + 0.5 * (detective == kNone ? 0.5 : at(w.people, detective).integrity);
            if (w.now >= limit - kHour && h.extended < 100 && wish < 0.5 * (1.1 - care)) { // they do not let go
                h.extended = 100;
                h.until = limit + r.between(5, 20) * kHour;
                breach("detention_hours", h.agency, detective, at(s.cases, h.file).incident,
                       "held a person without charge for longer than the law allows");
                c.trust = clamp01(c.trust - 0.15);
                return schedule(h.until, EventType::CustodyStep, id);
            }
        }
        if (weight < 0.62) {
            ++s.stats.released;
            c.trust = clamp01(c.trust - (did ? 0.02 : 0.15));
            recallPerson(h.civilian, RecallKind::Released, kNone, 0.5);
            if (h.file != kNone) {
                Case& f = at(s.cases, h.file);
                f.stage = CaseStage::Open;
                f.next = w.now + 3 * kDay;
                f.wrong |= !did && weight < 0.2;
                if (!did && weight < 0.2) ++s.stats.wrongful, detentionReview(h, grounds, false);
                const bool objects = h.extended >= 100 && r.chance(0.3 + 0.5 * p.civic);
                if (objects) // the person knows how long it was, and a lawyer knows what the law says
                    for (auto& b : w.law.breaches)
                        if (b.incident == f.incident && b.agency == h.agency) breachFound(b);
            }
            log(LogCategory::Incident, 0,
                "A person held by the " + at(w.agencies, h.agency).shortName + " is released without charge.", h.agency);
            return leave("released without charge");
        }
        ++s.stats.charged;
        ++p.charged;
        Case& f = at(s.cases, h.file);
        f.stage = CaseStage::Charged;
        for (auto& k : s.offences)
            if (k.incident == f.incident) k.solved = true;
        solved(f);
        const double severity = o ? o->severity : 0.3;
        h.stage = CustodyStage::Remanded;
        h.until = w.now + r.between(20, 50) * kDay;
        schedule(h.until, EventType::CustodyStep, id);
        if (severity > 0.55 || p.arrests > 3) { // stays in custody until the court decides
            for (const auto& b : w.buildings)
                if (b.kind == BuildingKind::Prison) {
                    c.body.at = {PlaceKind::Building, b.id};
                    c.node = b.node;
                    h.building = b.id;
                    civilianEnter(c, b.id);
                    c.state = CivilianState::Custody;
                    break;
                }
            h.outcome = "charged and remanded";
        } else {
            h.outcome = "charged and released until the hearing";
            at(w.civilians, h.civilian).state = CivilianState::Errand;
            goHome(h.civilian);
        }
        return;
    }
    // The court. It is outside this simulation; only its decision arrives.
    const bool inside = c.state == CivilianState::Custody;
    if (!did && r.chance(0.8)) {
        ++s.stats.wrongful;
        if (h.file != kNone) at(s.cases, h.file).wrong = true;
        detentionReview(h, h.file == kNone ? 0 : weightOf(at(s.cases, h.file), h.civilian), true);
        c.trust = clamp01(c.trust - 0.2);
        log(LogCategory::Accountability, 1,
            "A court clears a person whom the " + at(w.agencies, h.agency).shortName + " had charged.", h.agency);
        if (inside) return leave("cleared by the court");
        h.stage = CustodyStage::Over, h.outcome = "cleared by the court";
        return;
    }
    p.need = clamp01(p.need + 0.05);
    p.conscience = clamp01(p.conscience + r.range(-0.05, 0.12));
    if (inside && o && o->severity > 0.7 && h.outcome != "serving a sentence") {
        h.outcome = "serving a sentence";
        h.until = w.now + r.between(60, 400) * kDay;
        return schedule(h.until, EventType::CustodyStep, id);
    }
    if (inside) return leave("released after the sentence");
    h.stage = CustodyStage::Over, h.outcome = "sentenced without prison";
}

/// The people it concerned hear that it was cleared up.
void Simulation::solved(const Case& f) {
    for (const auto& o : w.society.offences) {
        if (o.incident != f.incident) continue;
        if (o.victim != kNone) {
            Civilian& c = at(w.civilians, o.victim);
            c.trust = clamp01(c.trust + 0.12);
            soul(o.victim).fear *= 0.6;
        }
        if (o.vehicle != kNone) vehicleFound(o.vehicle);
        District& d = at(w.districts, o.district);
        d.confidence = clamp01(d.confidence + 0.002 + 0.004 * o.severity);
    }
}

void Simulation::vehicleFound(Id vehicle) {
    auto& gone = w.society.stolen;
    const auto it = std::find(gone.begin(), gone.end(), vehicle);
    if (it == gone.end()) return;
    gone.erase(it);
    ++w.society.stats.vehiclesFound;
}

} // namespace metro
