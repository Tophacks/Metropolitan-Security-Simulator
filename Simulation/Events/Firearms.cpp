// SPDX-License-Identifier: Apache-2.0
// Firearms as things with a state: drawn or put away, loaded or empty, in somebody's possession. The numbers are those of a game
// and describe no real product. A discharge is an event on record: who, from where, at whom, what was struck, and how it was
// reviewed.
#include "Establishment/Establishment.h"
#include "Institutions/Fleet.h"
#include "World/Identity.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr int kLoad = 8, kReserve = 16, kLoadOfOthers = 5;
constexpr SimTime kDraw = 2, kReload = 4;
constexpr size_t kDischargesKept = 2000;
constexpr double kReach = 70, kPerRound = 2; ///< metres that a miss goes on; what a round costs an agency
constexpr double kHeard = 60;                ///< metres within which people understand what they hear
constexpr double kDent = 0.07, kHole = 0.05; ///< damage to a vehicle and to a wall
bool officerKey(int64_t who) { return who % 4 == 2; }
} // namespace

const Firearm* Simulation::firearmOf(int64_t who) const {
    const auto& all = w.society.firearms;
    const auto i = std::lower_bound(all.begin(), all.end(), who, [](const Firearm& a, int64_t k) { return a.who < k; });
    return i != all.end() && i->who == who ? &*i : nullptr;
}

/// The weapon of somebody who has one. It is there from the first time that it matters.
Firearm& Simulation::firearm(int64_t who, Id item) {
    auto& all = w.society.firearms;
    auto i = std::lower_bound(all.begin(), all.end(), who, [](const Firearm& a, int64_t k) { return a.who < k; });
    if (i == all.end() || i->who != who) {
        Firearm f;
        f.who = who;
        f.loaded = officerKey(who) ? kLoad : kLoadOfOthers;
        f.spare = officerKey(who) ? kReserve : static_cast<int>(who / 4 % 3) * 3;
        i = all.insert(i, f);
    }
    i->item = item;
    return *i;
}

const Body& Simulation::bodyOf(int64_t who) const {
    const Id id = static_cast<Id>(who / 4);
    return officerKey(who) ? at(w.people, id).body : at(w.civilians, id).body;
}

/// What can be seen of handling a weapon.
void Simulation::handles(Id contact, MomentKind kind, int64_t who, int64_t target, const std::string& tool) {
    Moment m;
    m.t = w.now, m.contact = contact, m.kind = kind, m.who = who, m.target = target, m.tool = tool;
    double h;
    bodyPosition(bodyOf(who), m.x, m.y, h);
    bodyPosition(bodyOf(target), m.tx, m.ty, h);
    keepMoment(std::move(m));
}

/// Whether the weapon can be used at this second. If not, the next thing that has to be done with it is begun.
bool Simulation::readyToFire(Firearm& f, Id contact, int64_t target) {
    if (w.now < f.ready) return false;
    if (!f.drawn) {
        f.drawn = true, f.ready = w.now + kDraw;
        handles(contact, MomentKind::Draw, f.who, target);
        return false;
    }
    if (f.loaded > 0) return true;
    if (f.spare <= 0) return false;
    const int load = std::min(officerKey(f.who) ? kLoad : kLoadOfOthers, f.spare);
    f.loaded = load, f.spare -= load, f.ready = w.now + kReload;
    handles(contact, MomentKind::Reload, f.who, target);
    return false;
}

void Simulation::holster(int64_t who, Id contact, int64_t target) {
    auto& all = w.society.firearms;
    const auto i = std::lower_bound(all.begin(), all.end(), who, [](const Firearm& a, int64_t k) { return a.who < k; });
    if (i == all.end() || i->who != who || !i->drawn) return;
    i->drawn = false;
    handles(contact, MomentKind::Holster, who, target);
}

/// One round leaves the weapon. If it does not reach the target, it goes on until something is in its way.
Discharge& Simulation::discharge(Firearm& f, Id contact, Id incident, int64_t target, bool hit, const std::string& tool) {
    --f.loaded, ++f.fired;
    auto& list = w.society.discharges;
    Discharge d;
    d.id = w.society.stats.discharges++;
    d.t = w.now, d.who = f.who, d.target = target, d.contact = contact, d.incident = incident;
    d.hit = hit, d.left = f.loaded, d.tool = tool;
    double h;
    bodyPosition(bodyOf(f.who), d.x, d.y, h);
    bodyPosition(bodyOf(target), d.tx, d.ty, h);
    if (!hit) goesWide(d);
    if (list.size() >= kDischargesKept) list.erase(list.begin(), list.begin() + kDischargesKept / 8);
    const Point2 from{d.x, d.y};
    list.push_back(std::move(d));
    startle(from);
    return list.back();
}

/// Whoever hears it nearby gets a fright, and many do not stay. Some freeze, some are too far away to understand.
void Simulation::startle(Point2 from) {
    Rng& r = w.society.rng;
    std::vector<Id> leave;
    for (const auto& o : w.civilians) {
        if (o.inside != kNone || !atLarge(o)) continue;
        double x, y, h;
        bodyPosition(o.body, x, y, h);
        const double away = std::hypot(x - from.x, y - from.y);
        if (away > kHeard) continue;
        Character& p = soul(o.id);
        if (p.errand == Errand::Fight || inContact(o.id)) continue;
        p.fear = clamp01(p.fear + 0.3 * (1.4 - o.bravery) * (1 - 0.7 * away / kHeard));
        if (o.mover != kNone || o.body.at.kind != PlaceKind::Point) continue;
        if (p.errand != Errand::Assemble && p.errand != Errand::None && p.errand != Errand::Flee) continue;
        if (r.uniform() < 0.1 + 0.8 * p.fear) leave.push_back(o.id);
    }
    for (Id o : leave) {
        if (soul(o).errand == Errand::Assemble) {
            Assembly& a = at(w.society.assemblies, soul(o).task);
            for (auto& m : a.members)
                if (m.civilian == o && m.presence == Presence::Here) leaveAssembly(a, m);
        } else {
            goHome(o);
        }
        if (const Id m = at(w.civilians, o).mover; m != kNone && at(w.movers, m).mode == TravelMode::Walk)
            at(w.movers, m).speedFactor *= 1.6; // in a hurry
    }
}

/// Where a miss ends: a wall, a vehicle, somebody who had nothing to do with it, or nowhere.
void Simulation::goesWide(Discharge& d) {
    Rng& r = w.society.rng;
    const double off = r.range(0.025, 0.12), side = r.uniform() < 0.5 ? -1 : 1, low = r.uniform();
    const double aim = std::atan2(d.ty - d.y, d.tx - d.x);
    double way = aim + side * off;
    // Whoever shoots past the corner they stand at misses on the open side of it.
    const auto open = [&](double to) { return inSight(d.x, d.y, d.x + 1.5 * std::cos(to), d.y + 1.5 * std::sin(to)); };
    Id indoors = d.contact >= 0 ? at(w.society.contacts, d.contact).building : kNone;
    int level = d.contact >= 0 ? at(w.society.contacts, d.contact).floor : 0;
    if (const auto* f = combatant(d.who)) indoors = f->at.building, level = f->at.floor;
    if (indoors == kNone && !open(way)) way = open(aim - side * off) ? aim - side * off : aim;
    const double c = std::cos(way), s = std::sin(way);
    const double away = std::hypot(d.tx - d.x, d.ty - d.y);
    double end = kReach;
    Id car = kNone, person = kNone;
    bool officer = false;
    // How far along the line something lies whose middle is at (x, y), and how far beside it.
    const auto along = [&](double x, double y) { return (x - d.x) * c + (y - d.y) * s; };
    const auto beside = [&](double x, double y) { return std::abs((y - d.y) * c - (x - d.x) * s); };
    for (const auto& v : w.vehicles) {
        if (v.mover != kNone || v.place.kind == PlaceKind::None || v.place.kind == PlaceKind::Vehicle) continue;
        if (v.place.kind == PlaceKind::Space)
            if (const Space& p = at(parking_->spaces, v.place.id); p.level < 0 || p.kind == SpaceKind::EngineBay) continue;
        double x, y, h;
        vehiclePosition(v, x, y, h);
        const double u = along(x, y), turn = std::remainder(h - way, 6.283185307179586);
        const double half = std::abs(std::sin(turn)) * vehicleLength(v.kind) / 2 + std::abs(std::cos(turn)) * 0.95;
        if (u < 2 || u >= end || beside(x, y) > half) continue;
        end = u, car = v.id;
    }
    const auto stands = [&](int64_t who, const Body& b) {
        if (who == d.who || who == d.target || b.mover != kNone || b.at.kind != PlaceKind::Point) return;
        const double u = along(b.at.x, b.at.y);
        if (u < 1.5 || u >= end || beside(b.at.x, b.at.y) > 0.3 || low > 0.35) return;
        end = u, car = kNone, person = static_cast<Id>(who / 4), officer = officerKey(who);
    };
    for (const auto& x : w.civilians)
        if (x.inside == kNone && atLarge(x)) stands(4 * int64_t{x.id} + 1, x.body);
    for (const auto& x : w.people)
        if (x.status == PersonStatus::Active) stands(4 * int64_t{x.id} + 2, x.body);
    if (indoors != kNone) { // the rooms are what is around them there, and nobody in the street is
        end = wallBehind(indoors, level, d.x, d.y, way, away), car = person = kNone;
        d.building = indoors;
        if (low < 0.5) addDamage(TargetKind::Building, d.building, kHole, d.incident);
    } else if (!inSight(d.x, d.y, d.x + end * c, d.y + end * s)) { // a wall comes first
        car = person = kNone;
        double near = 0;
        for (int k = 0; k < 9; ++k)
            (inSight(d.x, d.y, d.x + (near + end) / 2 * c, d.y + (near + end) / 2 * s) ? near : end) = (near + end) / 2;
        for (const auto& b : w.buildings)
            if (std::hypot(b.x - d.x - end * c, b.y - d.y - end * s) < std::hypot(b.width, b.depth) / 2 + 1 &&
                (d.building == kNone ||
                 std::hypot(b.x - d.x - end * c, b.y - d.y - end * s) <
                     std::hypot(at(w.buildings, d.building).x - d.x - end * c, at(w.buildings, d.building).y - d.y - end * s)))
                d.building = b.id;
        if (low < 0.5 && d.building != kNone) addDamage(TargetKind::Building, d.building, kHole, d.incident);
    }
    d.tx = d.x + end * c, d.ty = d.y + end * s;
    if (car != kNone) {
        d.vehicle = car;
        ++w.society.stats.vehiclesStruck;
        addDamage(TargetKind::Vehicle, car, kDent, d.incident);
    }
    if (person == kNone || (officer && d.incident == kNone)) return;
    d.struck = 4 * int64_t{person} + (officer ? 2 : 1);
    ++w.society.stats.strays;
    const double harm = r.range(0.2, 0.8);
    if (officer) {
        est::Establishment e(*this);
        const double left = harm * (1 - 0.8 * e.protectionOf(person));
        e.injured(person, left, at(w.incidents, d.incident), true);
        if (at(w.people, person).status != PersonStatus::Active) officerDown(person, left, d.incident);
        return;
    }
    newPatient(person, harm, d.incident);
    const Id district = d.incident != kNone ? at(w.incidents, d.incident).district
                                            : at(w.nodes, nodeOf(at(w.civilians, person).body.at)).district;
    log(LogCategory::Incident, 2,
        identityOf(at(w.civilians, person).body.look).name + ", who was passing by, is hit by a stray round in " +
            at(w.districts, district).name + ".",
        kNone, d.incident);
    if (!officerKey(d.who)) return;
    Inquiry q;
    q.about = About::Force;
    q.officer = static_cast<Id>(d.who / 4), q.civilian = person, q.incident = d.incident, q.contact = d.contact;
    q.truth = natureOfError(q.officer), q.harm = harm, q.complaint = true;
    openInquiry(std::move(q), nullptr);
    d.inquiry = sizeOf(w.society.inquiries) - 1;
}

/// Every use of a firearm by an officer is looked at afterwards, also when nobody was hit.
void Simulation::reviewDischarges(const PoliceContact& k) {
    std::vector<Id> done;
    for (size_t n = w.society.discharges.size(); n-- > 0;) {
        Discharge& d = w.society.discharges[n];
        if (d.t < k.started) break;
        if (d.contact != k.id || !officerKey(d.who) || d.inquiry != kNone) continue;
        const Id officer = static_cast<Id>(d.who / 4);
        Id found = kNone;
        for (const auto& q : w.society.inquiries)
            if (q.contact == k.id && q.officer == officer && q.about == About::Force) found = q.id;
        if (found == kNone) {
            Inquiry q;
            q.about = About::Force;
            q.officer = officer, q.civilian = k.civilian, q.incident = k.incident, q.contact = k.id;
            q.truth = d.danger ? Nature::NoFault : natureOfError(officer);
            q.harm = 0.05;
            openInquiry(std::move(q), &k);
            found = sizeOf(w.society.inquiries) - 1;
        }
        d.inquiry = found;
    }
}

/// The weapon is taken from the person. It is evidence, and their group has one fewer.
void Simulation::seize(PoliceContact& k) {
    if (k.carries != Carries::Weapon) return;
    ++w.society.stats.seized;
    if (const Id n = soul(k.civilian).network; n != kNone && at(w.regional.networks, n).arms > 0)
        --at(w.regional.networks, n).arms;
    auto& all = w.society.firearms;
    all.erase(std::remove_if(all.begin(), all.end(), [&](const Firearm& f) { return f.who == 4 * int64_t{k.civilian} + 1; }),
              all.end());
    if (const Id f = k.file != kNone ? k.file : caseOf(k.incident); f != kNone)
        at(w.society.cases, f).clues.push_back({ClueKind::Witness, k.civilian, 0.5, w.now});
}

/// What was used is replaced: for officers from the stores of their agency, for others from what their group can pay.
void Simulation::firearmsDay() {
    for (auto& f : w.society.firearms) {
        if (!officerKey(f.who)) {
            const Id n = soul(static_cast<Id>(f.who / 4)).network;
            if (n == kNone || f.spare >= kLoadOfOthers || at(w.regional.networks, n).funds < 200) continue;
            f.spare = kLoadOfOthers;
            at(w.regional.networks, n).funds -= 200;
            continue;
        }
        const Person& p = at(w.people, static_cast<Id>(f.who / 4));
        if (p.unit == kNone || !engaged(p.unit)) f.drawn = false; // nobody carries it in the hand from one shift to the next
        const int missing = kLoad - f.loaded + kReserve - f.spare;
        if (p.unit != kNone || !missing) continue;
        Agency& ag = at(w.agencies, p.agency);
        ag.balance -= kPerRound * missing;
        ag.spentEquipment += kPerRound * missing;
        f.loaded = kLoad, f.spare = kReserve;
    }
}

} // namespace metro
