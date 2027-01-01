// SPDX-License-Identifier: Apache-2.0
// The working day. Every shift runs the same cycle without outside orders: handover, briefing, equipment, then patrol, community
// visits, casework, reports and a break in an order the crews choose, and handover again. A call interrupts anything, at a price.
// This file sets the frame of a shift. Within it, individual officers decide for themselves: see Intelligence/OfficerDuty.cpp.
#include "Institutions/Duties.h"
#include "Institutions/Fleet.h"
#include "Establishment/Establishment.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr SimTime kShift = 8 * kHour;
constexpr SimTime kHandover = 40 * kMinute; ///< crews turn for home this long before the end of the shift
constexpr double kServiceMetres = 6e6;
constexpr SimTime kServiceInterval = 60 * kDay;

/// How a member at a desk spends a shift, in minutes. The rest of the eight hours is the member's own trade.
constexpr double kDeskBriefing = 20, kDeskBreak = 30, kDeskHandover = 15, kDeskWork = 415;
/// Classes of vehicle an agency always wants on the road. Tactical teams are on call, and detectives keep office hours.
constexpr bool minimumCrewing(VehicleKind k) {
    return k != VehicleKind::UnmarkedCar && k != VehicleKind::ArmouredResponse && k < VehicleKind::CommandVehicle;
}
} // namespace

SimTime Simulation::endOfShift(SimTime t) const { return t + kShift - (t + 2 * kHour) % kShift; } // 06:00, 14:00 and 22:00

void Simulation::setDuty(Unit& u, Duty duty) {
    if (u.agency != kNone)
        at(w.agencies, u.agency).ops.minutes[idx(u.duty)] +=
            static_cast<double>(w.now - u.dutySince) / kMinute * static_cast<double>(u.crew.size());
    u.duty = duty;
    u.dutySince = w.now;
}

Id Simulation::homeNode(const Vehicle& v) const {
    const Building& home = at(w.buildings, v.home);
    const auto& water = at(w.districts, home.district).waterNodes;
    return isVessel(v.kind) && !water.empty() ? water[water.size() / 2] : home.node;
}

// --- Start and end of a shift -----------------------------------------------------------------------------------------------

void Simulation::serviceFleet(Agency& ag) {
    Rng& r = rng(Stream::Operations);
    int inWorkshop = 0;
    for (Id v : ag.vehicles) inWorkshop += at(w.vehicles, v).status == VehicleStatus::Servicing;
    const int bays = 1 + sizeOf(ag.vehicles) / 10;
    const double care = effectOf(ag, Policy::FleetMaintenance);
    for (Id id : ag.vehicles) {
        Vehicle& v = at(w.vehicles, id);
        if (inWorkshop >= bays || ag.balance <= 0) return;
        if (v.status != VehicleStatus::Available || !atBase(v)) continue;
        const bool flown = isAircraft(v.kind) && aircraftDue(v);
        if (!flown && v.metres - v.servicedAt < kServiceMetres && w.now - v.lastService < kServiceInterval) continue;
        if (!flown && !r.chance(0.1 + 0.6 * care)) continue; // put off until another day, which nobody does with a helicopter
        if (isAircraft(v.kind)) aircraftOf(id)->servicedAt = aircraftOf(id)->hours;
        const double gain = 0.02 + 0.03 * care, cost = 0.6 * gain * vehiclePrice(v.kind);
        v.status = VehicleStatus::Servicing;
        v.condition = std::min(1.0, v.condition + gain);
        v.servicedAt = v.metres;
        v.lastService = w.now;
        ag.balance -= cost;
        ag.spentFleet += cost;
        ++ag.ops.services;
        ++inWorkshop;
        schedule(w.now + r.between(6, 22) * kHour, EventType::VehicleServiced, id);
    }
}

void Simulation::shiftChange() {
    std::vector<std::pair<int, int>> before;
    for (const auto& ag : w.agencies) before.push_back({ag.ops.handovers, ag.ops.missedHandovers});
    for (auto& u : w.units)
        if (u.status != UnitStatus::OffDuty && u.incident == kNone) standDown(u.id);
    for (auto& p : w.people)
        if (p.unit == kNone) {
            p.onDuty = false;
            if (minds()) shiftEnd(p.id);
        }
    for (auto& ag : w.agencies) {
        const int done = ag.ops.handovers - at(before, ag.id).first, missed = ag.ops.missedHandovers - at(before, ag.id).second;
        if (done + missed) ag.handoverQuality = lerp(ag.handoverQuality, static_cast<double>(done) / (done + missed), 0.2);
        serviceFleet(ag);
    }

    // People free for this shift, by agency. Office holders command and do not crew vehicles.
    std::vector<std::vector<Id>> ready(w.agencies.size());
    Rng& r = rng(Stream::Institutions);
    for (auto& p : w.people) {
        if (p.status != PersonStatus::Active || p.unit != kNone || p.fatigue > 0.92 || p.leaveUntil > w.now) continue;
        if (p.official != kNone && holdsPost(p)) continue;
        const Agency& ag = at(w.agencies, p.agency);
        const bool due = rostered(p, w.now);
        const bool overtime = !due && p.fatigue < 0.35 && r.chance(0.12 * effectOf(ag, Policy::OvertimeUse));
        if ((!due && !overtime) || !willing(p, overtime)) continue;
        if (overtime) {
            Agency& payer = at(w.agencies, p.agency);
            const double cost = w.scenario.tuning.monthlyWage / 20 * 1.5;
            payer.balance -= cost;
            payer.spentPayroll += cost;
        }
        p.fatigue = std::min(1.0, p.fatigue + (overtime ? 0.24 : 0.16) * (reformed(ag, Reform::ShiftModernisation) ? 0.75 : 1));
        p.onDuty = true;
        at(ready, p.agency).push_back(p.id);
    }

    for (auto& ag : w.agencies) {
        auto& crew = at(ready, ag.id);
        callBack(ag, crew);
        std::stable_sort(crew.begin(), crew.end(), [&](Id a, Id b) { return at(w.people, a).rank > at(w.people, b).rank; });
        if (minds())
            for (Id p : crew) shiftStart(p);
        const bool supervised = !crew.empty() && at(w.people, crew[0]).rank > 0;
        const double briefing =
            clamp01(0.05 + 0.5 * commandOf(ag, Branch::Patrol) + 0.25 * ag.handoverQuality + (supervised ? 0.12 : 0));

        // The next member for a vehicle: detectives take unmarked cars, uniformed members everything else, and people who work
        // from the vehicle's own district come first.
        const auto suits = [&](Id p, VehicleKind k, bool strict) {
            const Branch b = at(w.people, p).branch;
            return k == VehicleKind::UnmarkedCar && strict ? b == Branch::Investigation : b == Branch::Patrol;
        };
        const auto available = [&](VehicleKind k) {
            return std::count_if(crew.begin(), crew.end(), [&](Id p) { return suits(p, k, false) || suits(p, k, true); });
        };
        const auto take = [&](const Vehicle& v, Id district) {
            const VehicleKind k = v.kind;
            size_t best = 0;
            int bestScore = -100;
            const auto specialist = [&](Id p) { // where the law applies, response vehicles are for those trained for them
                const Id d = p < sizeOf(w.establishment.members) ? at(w.establishment.members, p).division : kNone;
                return d >= 0 && at(w.establishment.divisions, d).kind == est::DivisionKind::EmergencyResponse;
            };
            // Members of the smaller teams take their own vehicle, and nobody else does.
            const auto keepsTo = [&](Id p, const Vehicle& own) {
                const est::State& e = w.establishment;
                const auto standby = [&](Id d) { return onCall(at(e.divisions, d).kind); };
                const Id mine = p < sizeOf(e.members) ? at(e.members, p).division : kNone, its = reservedFor(own);
                if (mine != kNone && mine == its && standby(mine)) return 1;
                return (mine != kNone && standby(mine)) || its != kNone ? -1 : 0;
            };
            for (size_t i = 0; i < crew.size(); ++i) {
                if (!suits(crew[i], k, true) && !suits(crew[i], k, false)) continue;
                const int score = 2 * suits(crew[i], k, true) + (at(w.people, crew[i]).district == district) +
                                  est::Establishment(*this).seated(crew[i], v.id) +
                                  (w.law.enabled ? 6 * (specialist(crew[i]) == provides(k, Capability::Tactical)) : 0) +
                                  (w.law.enabled ? 9 * keepsTo(crew[i], v) : 0) +
                                  3 * at(w.people, crew[i]).body.at.is(PlaceKind::Building, v.home); // already here
                if (score > bestScore) bestScore = score, best = i;
            }
            const Id p = crew[best];
            crew.erase(crew.begin() + static_cast<std::ptrdiff_t>(best));
            return p;
        };

        // Field vehicle kinds evenly: the kind with the smallest fielded share goes next. Damaged stations field fewer vehicles.
        std::array<int, kVehicleKindCount> owned{}, fielded{};
        std::vector<Id> pool;
        for (Id v : ag.vehicles) {
            const Vehicle& c = at(w.vehicles, v);
            if (c.status != VehicleStatus::Available || !atBase(c)) continue;
            if (at(w.buildings, c.home).condition < 0.4 && c.id % 2) continue;
            ++owned[idx(c.kind)];
            pool.push_back(v);
        }
        int crews = 0;
        while (!pool.empty()) {
            size_t pick = pool.size();
            double best = 2;
            std::array<std::ptrdiff_t, kVehicleKindCount> free{};
            for (size_t k = 0; k < free.size(); ++k)
                if (owned[k]) free[k] = available(static_cast<VehicleKind>(k));
            for (size_t i = 0; i < pool.size(); ++i) {
                const size_t k = idx(at(w.vehicles, pool[i]).kind);
                const bool first = w.law.enabled && static_cast<VehicleKind>(k) == VehicleKind::ArmouredResponse &&
                                   fielded[k] < (w.campaign.on ? 3 : 2);             // operations need more of them
                const double share = first ? -0.5 : (fielded[k] + 0.5) / owned[k];   // response teams choose their people early
                if (const Id d = reservedFor(at(w.vehicles, pool[i])); d != kNone) { // stays in without enough of its own people
                    const auto own = std::count_if(crew.begin(), crew.end(), [&](Id p) {
                        return at(w.establishment.members, p).division == d && suits(p, static_cast<VehicleKind>(k), false);
                    });
                    if (own < crewSize(static_cast<VehicleKind>(k))) continue;
                    if (best > -1) best = -1, pick = i; // before the patrol cars, which would take its people
                    continue;
                }
                if (share < best && crewSize(static_cast<VehicleKind>(k)) <= free[k]) best = share, pick = i;
            }
            if (pick == pool.size()) break;
            Vehicle& v = at(w.vehicles, pool[pick]);
            pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(pick));
            ++fielded[idx(v.kind)];
            ++crews;

            std::vector<Id> team;
            const Id district = at(w.buildings, v.home).district;
            for (int k = 0; k < crewSize(v.kind); ++k) team.push_back(take(v, district));
            fieldUnit(v, team, briefing);
        }
        deskShift(ag, crew, crews);
        if (minds())
            for (Id p : crew) think(p, 5 * kMinute);
    }

    // Those who are off go home, those called in at short notice come, and the next shift sets out in time.
    const SimTime next = endOfShift(w.now);
    for (const auto& p : w.people) {
        if (p.home == kNone || p.status == PersonStatus::Deceased ||
            (p.status >= PersonStatus::Retired && p.body.at.is(PlaceKind::Building, p.home)))
            continue;
        schedule(w.now + (p.onDuty ? 1 : 4 + p.id * 7 % 15) * kMinute, EventType::OfficerMoves, p.id);
        if (p.status != PersonStatus::Active || holdsPost(p) || !rostered(p, next)) continue;
        const Building &a = at(w.buildings, p.home), &b = at(w.buildings, p.station);
        const auto travel = static_cast<SimTime>((std::abs(a.x - b.x) + std::abs(a.y - b.y)) / 7);
        schedule(std::max(w.now + 20 * kMinute, next - travel - (20 + p.id * 11 % 25) * kMinute), EventType::OfficerMoves, p.id);
    }
}

/// Teams that wait for a call with a vehicle of their own. Air support is one of them as soon as the city has a helicopter.
bool Simulation::onCall(est::DivisionKind k) const {
    return est::standby(k) || (k == est::DivisionKind::AirSupport && w.aviation.enabled);
}

/// The small division that alone uses this vehicle, if there is one.
Id Simulation::reservedFor(const Vehicle& v) const {
    const est::State& e = w.establishment;
    if (!w.law.enabled || v.id >= sizeOf(e.vehicleDivision)) return kNone;
    const Id d = at(e.vehicleDivision, v.id);
    if (d == kNone || !onCall(at(e.divisions, d).kind)) return kNone;
    return v.kind == VehicleKind::Ambulance || v.kind >= VehicleKind::SupportVan ? d : kNone;
}

/// Puts a crew in charge of a vehicle for the rest of the shift.
void Simulation::fieldUnit(Vehicle& v, const std::vector<Id>& crew, double briefing) {
    Id uid = kNone;
    for (const auto& u : w.units)
        if (u.status == UnitStatus::OffDuty) {
            uid = u.id;
            break;
        }
    if (uid == kNone) {
        uid = sizeOf(w.units);
        w.units.emplace_back();
    }
    Unit& u = at(w.units, uid);
    const int chain = u.chain;
    u = Unit{};
    u.chain = chain;
    u.id = uid;
    u.agency = v.agency;
    u.vehicle = v.id;
    u.node = homeNode(v);
    u.duty = Duty::Briefing;
    u.dutySince = u.shiftStart = w.now;
    u.shiftEnds = endOfShift(w.now);
    u.crew = crew;
    for (Id p : crew) at(w.people, p).unit = uid;
    v.status = VehicleStatus::InUse;
    v.unit = uid;
    u.kit = 0.85 * est::crewReadiness(*this, uid); // before the crew has checked what it carries
    u.briefing = briefing;                         // counts only once the crew has heard all of it; see dutyDone
    planPatrol(uid, 12, 20);
    if (minds())
        for (size_t k = 1; k < crew.size(); ++k) think(crew[k], 5 * kMinute);
}

/// A vehicle that comes in after the shift change goes to members of the new shift who were left without one.
void Simulation::relieve(Id vehicle) {
    Vehicle& v = at(w.vehicles, vehicle);
    const Agency& ag = at(w.agencies, v.agency);
    if (v.status != VehicleStatus::Available || !atBase(v) || endOfShift(w.now) - w.now < 2 * kHour) return;
    if (at(w.buildings, v.home).condition < 0.4 && v.id % 2) return;
    std::vector<std::pair<int, Id>> free;
    const Id reserved = reservedFor(v);
    for (const auto& p : w.people) {
        if (reserved != kNone && at(w.establishment.members, p.id).division != reserved) continue;
        if (p.agency != ag.id || !p.onDuty || p.unit != kNone || p.status != PersonStatus::Active || holdsPost(p)) continue;
        const bool detective = v.kind == VehicleKind::UnmarkedCar && p.branch == Branch::Investigation;
        if (!detective && p.branch != Branch::Patrol) continue;
        free.push_back(
            {-(4 * p.body.at.is(PlaceKind::Building, v.home) + 2 * detective + est::Establishment(*this).seated(p.id, v.id)),
             p.id});
    }
    const size_t seats = static_cast<size_t>(crewSize(v.kind));
    if (free.size() < seats) return;
    std::sort(free.begin(), free.end());
    std::vector<Id> crew;
    for (size_t k = 0; k < seats; ++k) crew.push_back(free[k].second);
    std::stable_sort(crew.begin(), crew.end(), [&](Id a, Id b) { return at(w.people, a).rank > at(w.people, b).rank; });
    if (minds())
        for (Id p : crew) finishActivity(p), ++mind(p).chain;
    fieldUnit(v, crew, 0.5 * clamp01(0.05 + 0.5 * commandOf(ag, Branch::Patrol) + 0.25 * ag.handoverQuality)); // a short briefing
}

/// Extra shifts are offered, not ordered; and nobody who is unwell is sent out.
bool Simulation::willing(const Person& p, bool overtime) const {
    if (!minds()) return true;
    const Officer& o = officer(p.id);
    if (o.mode != DutyMode::OffDuty || o.health < 0.35) return false;
    return !overtime || p.morale + 0.4 * o.trait(Trait::Conscientiousness) >= 0.55 + 0.5 * o.stress;
}

/// One crew for each class of everyday response vehicle is the least a shift can start with. If the roster does not give that,
/// rested members are called back on overtime.
void Simulation::callBack(Agency& ag, std::vector<Id>& crew) {
    std::array<bool, kVehicleKindCount> owned{};
    for (Id v : ag.vehicles) owned[idx(at(w.vehicles, v).kind)] |= at(w.vehicles, v).status == VehicleStatus::Available;
    int least = 0;
    for (size_t k = 0; k < owned.size(); ++k)
        if (owned[k] && minimumCrewing(static_cast<VehicleKind>(k))) least += crewSize(static_cast<VehicleKind>(k));
    for (Id p : crew) least -= at(w.people, p).branch == Branch::Patrol;
    for (; least > 0; --least) {
        Person* best = nullptr;
        for (auto& p : w.people)
            if (p.agency == ag.id && p.status == PersonStatus::Active && p.branch == Branch::Patrol && !p.onDuty &&
                p.unit == kNone && p.leaveUntil <= w.now && p.fatigue < 0.6 && !holdsPost(p) && willing(p, false) &&
                (!best || p.fatigue < best->fatigue))
                best = &p;
        if (!best) return;
        best->onDuty = true;
        best->fatigue = std::min(1.0, best->fatigue + 0.24);
        const double cost = w.scenario.tuning.monthlyWage / 20 * 1.5;
        ag.balance -= cost;
        ag.spentPayroll += cost;
        ++ag.ops.callBacks;
        crew.push_back(best->id);
    }
}

void Simulation::deskShift(Agency& ag, const std::vector<Id>& staff, int crews) {
    double dispatchers = 0, skill = 0, clerks = 0;
    for (Id id : staff) {
        Person& p = at(w.people, id);
        if (!minds()) p.fatigue = std::max(0.0, p.fatigue - 0.05); // station work leaves room to rest, see finishActivity
        auto& minutes = ag.ops.minutes;
        minutes[idx(Duty::Briefing)] += kDeskBriefing;
        minutes[idx(Duty::Break)] += kDeskBreak;
        minutes[idx(Duty::Handover)] += kDeskHandover;
        minutes[idx(deskDuty(p.branch))] += kDeskWork;
        switch (p.branch) {
        case Branch::Investigation:
            ag.caseMinutes += kDeskWork * (0.5 + p.skill);
            break;
        case Branch::Communications:
            ++dispatchers;
            skill += p.skill;
            break;
        case Branch::Administration:
            clerks += 0.6;
            break;
        case Branch::Patrol:
            clerks += 0.2; // members without a vehicle help with the paperwork
            break;
        default:
            break;
        }
    }
    const double filed = std::min(ag.backlog, clerks * (0.4 + commandOf(ag, Branch::Administration)));
    ag.backlog -= filed;
    ag.ops.reportsFiled += filed;

    // An understaffed desk hands its calls to a neighbouring centre, which is slower.
    const double cover = std::min(1.0, dispatchers / (1.0 + crews / 8.0));
    const double desk =
        dispatchers > 0 ? 0.3 + 0.5 * skill / dispatchers + 0.4 * (commandOf(ag, Branch::Communications) - 0.6) : 0;
    ag.dispatchQuality = clamp01(cover * desk + (1 - cover) * 0.3);
}

void Simulation::standDown(Id unit) {
    Unit& u = at(w.units, unit);
    Vehicle& v = at(w.vehicles, u.vehicle);
    dropTask(unit);
    u.incident = kNone;
    if (atBase(v)) {
        haltVehicle(v.id);
        return disband(u);
    }
    bool driver = false;
    for (Id p : u.crew) driver |= at(w.people, p).status == PersonStatus::Active;
    const bool flying = isAircraft(v.kind) && aloft(v.id); // whatever has happened, it has to come down where it belongs
    if (flying || (driver && v.status == VehicleStatus::InUse)) {
        const bool way = u.status == UnitStatus::Returning && (u.mover != kNone || flying);
        u.ending = true;
        if (!way) sendUnit(unit, homeNode(v), UnitStatus::Returning);
        return;
    }
    // The vehicle cannot go on. The crew finds its own way, and somebody comes for the vehicle.
    haltVehicle(v.id);
    alight(u);
    disband(u);
    strand(v.id);
}

void Simulation::disband(Unit& u) {
    taskAbandoned(u);
    Agency& ag = at(w.agencies, u.agency);
    setDuty(u, Duty::Standby);
    u.mover = kNone;
    u.ending = false;
    ag.backlog += u.reports; // somebody else will have to write them
    u.reports = 0;
    if (w.now >= u.shiftEnds) {
        ++(u.handedOver ? ag.ops.handovers : ag.ops.missedHandovers);
        if (!u.hadBreak && u.shiftEnds - u.shiftStart >= kShift) {
            ++ag.ops.missedBreaks;
            for (Id p : u.crew) at(w.people, p).fatigue = std::min(1.0, at(w.people, p).fatigue + 0.03);
        }
    }
    for (Id p : u.crew) {
        at(w.people, p).unit = kNone;
        at(w.people, p).onDuty = false;
    }
    if (minds())
        for (Id p : u.crew) shiftEnd(p);
    for (Id p : u.crew) { // they change at the station; whoever was relieved in the street sets off at once
        const bool street = w.society.enabled && at(w.people, p).body.at.kind == PlaceKind::Point;
        at(w.people, p).equipped = false;
        schedule(w.now + (5 + p % 13) * (street ? 1 : kMinute), EventType::OfficerMoves, p);
    }
    u.crew.clear();
    const Id vehicle = u.vehicle;
    const bool late = w.now > u.shiftEnds && endOfShift(w.now) - w.now < kShift; // the change itself hands out what is there
    if (u.vehicle != kNone) {
        Vehicle& v = at(w.vehicles, u.vehicle);
        v.unit = kNone;
        if (v.status == VehicleStatus::InUse) v.status = VehicleStatus::Available;
    }
    u.vehicle = kNone;
    u.incident = kNone;
    u.status = UnitStatus::OffDuty;
    if (late && vehicle != kNone) relieve(vehicle);
}

void Simulation::leaveCrew(Id person) {
    Person& p = at(w.people, person);
    if (p.unit == kNone) return;
    Unit& u = at(w.units, p.unit);
    if (u.incident == kNone) {
        if (atBase(at(w.vehicles, u.vehicle))) return standDown(u.id);
        // Out on the road: this member gets out, and the others take the vehicle home.
        const Id unit = u.id;
        if (u.crew.size() == 1) haltVehicle(u.vehicle), u.mover = kNone, alight(u);
        double x, y, h;
        vehiclePosition(at(w.vehicles, u.vehicle), x, y, h);
        if (!w.society.enabled || p.body.at.kind != PlaceKind::Point)
            p.body.at = {PlaceKind::Point, nodeOf({PlaceKind::Vehicle, u.vehicle}), x, y, h};
        if (u.crew.size() > 1) {
            u.crew.erase(std::find(u.crew.begin(), u.crew.end(), person));
            p.unit = kNone;
            p.onDuty = false;
            if (minds()) shiftEnd(person);
            schedule(w.now + kMinute, EventType::OfficerMoves, person);
        }
        return standDown(unit);
    }
    // The crew is at an incident: a colleague of the same agency steps in.
    Id relief = kNone;
    for (const auto& q : w.people)
        if (q.id != person && q.agency == u.agency && q.status == PersonStatus::Active && q.unit == kNone &&
            q.leaveUntil <= w.now && !holdsPost(q) && (!minds() || officer(q.id).mode <= DutyMode::Station) &&
            (relief == kNone || q.fatigue < at(w.people, relief).fatigue))
            relief = q.id;
    const auto place = std::find(u.crew.begin(), u.crew.end(), person);
    if (relief != kNone) {
        *place = relief;
        at(w.people, relief).unit = u.id;
        at(w.people, relief).onDuty = true;
        at(w.people, relief).equipped = true;
        // The relief is brought to the scene and the member it replaces is taken away from there.
        abandonJourney(at(w.people, relief).body);
        std::swap(at(w.people, relief).body.at, p.body.at);
        if (minds()) {
            shiftStart(relief);
            joinIncident(relief, u.status == UnitStatus::OnScene);
        }
    } else {
        u.crew.erase(place);
    }
    p.unit = kNone;
    p.onDuty = false;
    if (minds()) shiftEnd(person);
    schedule(w.now + kMinute, EventType::OfficerMoves, person);
}

// --- During a shift ---------------------------------------------------------------------------------------------------------

void Simulation::sendUnit(Id unit, Id node, UnitStatus status) {
    Unit& u = at(w.units, unit);
    const bool moving = u.mover != kNone;
    Vehicle& v = at(w.vehicles, u.vehicle);
    if (moving) haltVehicle(v.id), u.mover = kNone;
    u.node = nodeOf(v.place);
    u.status = status;
    taskBegins(u, node, status);
    if (minds() && status == UnitStatus::Responding) crewSent(u);
    const bool urgent = status == UnitStatus::Responding && !quiet_;
    // Call handling and turnout: crews already on the road leave sooner; preparedness and a good dispatch desk shorten both.
    SimTime delay = 0;
    if (urgent) {
        const Agency& ag = at(w.agencies, u.agency);
        delay = static_cast<SimTime>(rng(Stream::Dispatch).range(60, moving ? 120 : 240) *
                                     (1.3 - 0.6 * effectOf(ag, Policy::Preparedness)) * (1.35 - 0.65 * ag.dispatchQuality));
    }
    if (isAircraft(v.kind)) return fly(unit, node, status, delay);
    Place to{PlaceKind::Node, node};
    if (status == UnitStatus::Returning && !isVessel(v.kind))
        if (const Id s = findSpace(v, v.home, homeNode(v), true); s != kNone) to = {PlaceKind::Space, s};
    if (sector_ != kNone && !isVessel(v.kind)) { // a street to search
        const Edge& e = at(w.edges, sector_);
        const RoadSpot mid = streetSpot(sector_, e.length * along_, 0);
        to = kerbBeside({PlaceKind::Point, node, mid.x, mid.y, mid.heading}, vehicleLength(v.kind));
    } else if (goal_ != kNone) {
        to = kerbBeside(doorstep(goal_), vehicleLength(v.kind));
    } else if (status == UnitStatus::Responding && u.incident != kNone && !isVessel(v.kind)) {
        if (const Place* spot = spotOf(u.incident))
            to = kerbBeside(*spot, vehicleLength(v.kind), assemblyOf(u.incident) != kNone ? 18 : 0);
    }
    if (w.society.enabled)
        delay = std::max(delay, walkBack(unit));
    else
        board(u);
    const Id mover = startMover(MoverKind::Unit, unit, v.place, to, TravelMode::Drive, urgent ? 1.8 : 1.0, urgent, delay, v.id);
    at(w.units, unit).mover = mover;
}

void Simulation::planPatrol(Id unit, int minMinutes, int maxMinutes) {
    schedule(w.now + rng(Stream::Dispatch).between(minMinutes, maxMinutes) * kMinute, EventType::PatrolNext, unit,
             ++at(w.units, unit).chain);
}

/// Plans the end of a task, early enough to leave time for the handover.
void Simulation::planWork(const Unit& u, int least, int most) {
    const int left = std::max(1, static_cast<int>((u.shiftEnds - w.now) / kMinute) - 25);
    planPatrol(u.id, std::min(least, left), std::min(most, left));
}

void Simulation::patrolNext(Id unit, int chain) {
    Unit& u = at(w.units, unit);
    if (u.chain != chain) return;
    if (u.status != UnitStatus::Station && u.status != UnitStatus::Patrolling) return;
    if (u.mover != kNone || u.incident != kNone || aloft(u.vehicle)) return;
    if (u.status == UnitStatus::Station && !crewTogether(u)) { // waiting for somebody who is still on the way
        for (Id p : u.crew) officerMoves(p);
        return planPatrol(unit, 3, 6);
    }
    if (heldBack(u) && u.shiftEnds - w.now > 30 * kMinute) return planPatrol(unit, 2, 4);
    if (dutyDone(u)) nextDuty(u);
}

/// Books the result of what a crew has just finished. Returns false when the crew has nothing further to do this shift.
bool Simulation::dutyDone(Unit& u) {
    Agency& ag = at(w.agencies, u.agency);
    if (minds()) finishActivity(u.crew[0]);
    const auto writeReport = [&] {
        if (u.reports) --u.reports, ag.ops.reportsFiled += 1;
    };
    switch (u.duty) {
    case Duty::Briefing:
        ++ag.ops.briefings;
        setDuty(u, Duty::Equipment);
        planPatrol(u.id, 4, 10);
        return false;
    case Duty::Equipment:
        u.kit = est::crewReadiness(*this, u.id);
        break;
    case Duty::Break:
        u.hadBreak = true;
        ++ag.ops.breaks;
        for (Id p : u.crew)
            if (!minds() || p != u.crew[0]) // the one in charge has already rested, see finishActivity
                at(w.people, p).fatigue = std::max(0.0, at(w.people, p).fatigue - 0.02);
        break;
    case Duty::Reports:
        writeReport();
        break;
    case Duty::Community:
        meetCommunity(u);
        break;
    case Duty::Casework:
        for (Id p : u.crew) ag.caseMinutes += static_cast<double>(w.now - u.dutySince) / kMinute * (0.5 + at(w.people, p).skill);
        break;
    case Duty::Handover:
        for (int k = 0; k < 2 && u.reports; ++k) { // the last hour is for unfinished reports, if the crew takes the trouble
            if (minds() && !staysToWrite(at(w.people, u.crew[0]))) break;
            if (minds()) fileReport(u.crew[0]);
            writeReport();
        }
        u.handedOver = true; // from here on the crew waits at the station, still ready for a call
        setDuty(u, Duty::Standby);
        return false;
    default:
        break;
    }
    return true;
}

/// A crew without a call decides what the shift needs most.
void Simulation::nextDuty(Unit& u) {
    const Agency& ag = at(w.agencies, u.agency);
    Rng& r = rng(Stream::Operations);
    const VehicleKind kind = at(w.vehicles, u.vehicle).kind;
    if (u.shiftEnds - w.now <= kHandover) {
        if (u.handedOver) return;
        setDuty(u, Duty::Handover);
        if (minds())
            for (Id p : u.crew)
                if (mind(p).mode == DutyMode::Field || mind(p).mode == DutyMode::Aftercare)
                    enter(p, mind(p).mode, Activity::Return);
        sendUnit(u.id, homeNode(at(w.vehicles, u.vehicle)), UnitStatus::Returning);
        return;
    }
    const auto stay = [&](Duty duty, int least, int most) {
        setDuty(u, duty);
        if (minds()) return leadWork(u, duty == Duty::Break ? Activity::Rest : Activity::Desk, r.between(least, most));
        u.status = UnitStatus::Station;
        planWork(u, least, most);
    };
    const bool home = u.status == UnitStatus::Station;
    if (w.tasking.enabled && !home && !isAircraft(kind) && fuelOf(u.vehicle) < 0.2) // to the pump of the station
        return sendUnit(u.id, homeNode(at(w.vehicles, u.vehicle)), UnitStatus::Returning);
    if (minds() && home && mind(u.crew[0]).mode == DutyMode::Aftercare && mind(u.crew[0]).activity != Activity::Return)
        enter(u.crew[0], DutyMode::Station, Activity::Desk);
    if (!u.hadBreak && w.now - u.shiftStart >= 3 * kHour + u.id % 4 * 30 * kMinute) return stay(Duty::Break, 30, 30); // staggered
    if (isAircraft(kind) && patrolFlight(u)) return;
    const bool visit = !isVessel(kind) && !isAircraft(kind) && r.chance(0.2 * effectOf(ag, Policy::CommunityEngagement));
    if (minds()) {
        const bool detectives = kind == VehicleKind::UnmarkedCar && home && mind(u.crew[0]).mode == DutyMode::Station;
        if (detectives && r.chance(0.35 + 0.6 * effectOf(ag, Policy::InvestigationFocus))) return stay(Duty::Casework, 45, 90);
        // Crews who do not patrol, such as firefighters, meet residents on visits that the station arranges by day.
        const SimTime clock = w.now % kDay;
        if (!visit || !home || patrols(kind) || clock < 7 * kHour || clock > 20 * kHour) return leadNext(u);
        for (Id p : u.crew) ++mind(p).chain, enter(p, DutyMode::Field, p == u.crew[0] ? Activity::Contact : Activity::Patrol);
        setDuty(u, Duty::Community);
        const auto& streets = at(w.districts, at(w.buildings, at(w.vehicles, u.vehicle).home).district).roadNodes;
        sendUnit(u.id, at(streets, r.index(sizeOf(streets))), UnitStatus::Patrolling);
        return;
    }
    if (u.reports >= 2 || (u.reports && r.chance(0.5))) return stay(Duty::Reports, 20, 40);
    if (kind == VehicleKind::UnmarkedCar && r.chance(0.35 + 0.6 * effectOf(ag, Policy::InvestigationFocus)))
        return stay(Duty::Casework, 45, 90);

    const double patrol = patrols(kind) ? ag.patrolShare * (0.5 + effectOf(ag, Policy::VisiblePatrol)) : 0;
    if (!visit && !r.chance(patrol)) return stay(Duty::Administration, 20, 50);

    // Patrols drift toward districts where confidence is low, staying mostly near their own station.
    const District* d = &at(w.districts, at(w.buildings, at(w.vehicles, u.vehicle).home).district);
    if (r.chance(0.35)) {
        const District& other = at(w.districts, r.index(sizeOf(w.districts)));
        if (other.confidence < d->confidence || r.chance(0.3)) d = &other;
    }
    if (isVessel(kind) && d->waterNodes.empty()) return stay(Duty::Administration, 60, 60);
    const auto& nodes = isVessel(kind) ? d->waterNodes : d->roadNodes;
    setDuty(u, visit ? Duty::Community : Duty::Patrol);
    sendUnit(u.id, at(nodes, r.index(sizeOf(nodes))), UnitStatus::Patrolling);
}

void Simulation::meetCommunity(const Unit& u) {
    Agency& ag = at(w.agencies, u.agency);
    ++ag.ops.community;
    double manner = 0;
    for (Id id : u.crew) {
        const Person& p = at(w.people, id);
        manner += 0.35 * p.skill + 0.3 * p.integrity + 0.35 * p.morale - 0.15 * p.fatigue;
    }
    // A tired, resentful crew can leave people with a worse opinion than before.
    const double effect =
        manner / std::max<double>(1, static_cast<double>(u.crew.size())) + 0.3 * (commandOf(ag, Branch::Patrol) - 0.6) - 0.45;
    District& d = at(w.districts, at(w.nodes, u.node).district);
    d.confidence = sway(d.confidence, 0.0005 * effect * std::min(3.0, 50000 / std::max(1.0, d.representedResidents)));
    ag.reputation = sway(ag.reputation, 0.0003 * effect);
}

void Simulation::unitArrived(Id unit) {
    Unit& u = at(w.units, unit);
    taskArrived(u);
    if (u.status == UnitStatus::Returning && (u.ending || w.now >= u.shiftEnds)) {
        alight(u);
        u.status = UnitStatus::Station;
        return disband(u);
    }
    if (u.status == UnitStatus::Transporting) return delivered(unit);
    if (u.status != UnitStatus::Patrolling || u.duty == Duty::Community) alight(u);
    if (u.status == UnitStatus::Responding && u.incident != kNone) {
        u.status = UnitStatus::OnScene;
        Incident& inc = at(w.incidents, u.incident);
        if (inc.arrived == 0) {
            inc.arrived = w.now;
            inc.status = IncidentStatus::OnScene;
            const double seconds = static_cast<double>(w.now - inc.reported);
            w.todayResponse += seconds;
            ++w.todayResponses;
            for (AgencyStats* s : {&at(w.agencies, u.agency).stats, &at(w.agencies, u.agency).monthStats}) {
                s->responseSeconds += seconds;
                ++s->responses;
            }
        }
        if (minds()) crewArrived(unit);
        if (w.society.enabled) sceneArrived(unit), crewLooks(unit), takeUpWork(unit);
        return;
    }
    if (u.status == UnitStatus::Returning) {
        u.status = UnitStatus::Station;
        if (isAircraft(at(w.vehicles, u.vehicle).kind)) // over to the station on foot
            for (Id p : u.crew) schedule(w.now + 5, EventType::OfficerMoves, p);
        if (minds()) {
            if (mind(u.crew[0]).mode == DutyMode::Field)
                finishActivity(u.crew[0]), enter(u.crew[0], DutyMode::Station, Activity::Desk);
            for (size_t k = 1; k < u.crew.size(); ++k) {
                if (mind(u.crew[k]).mode == DutyMode::Field) enter(u.crew[k], DutyMode::Station, Activity::Desk);
                think(u.crew[k], 5 * kMinute);
            }
        }
    }
    if (w.society.enabled && u.status == UnitStatus::Patrolling && u.duty == Duty::Community) takeUpWork(unit);
    if (u.duty == Duty::Community)
        planWork(u, 20, 40);
    else if (u.duty == Duty::Handover)
        planPatrol(unit, 10, 20);
    else if (u.duty == Duty::Patrol)
        planWork(u, 10, 35);
    else
        planPatrol(unit, 3, 15);
}

void Simulation::releaseUnit(Id unit) {
    Unit& u = at(w.units, unit);
    if (w.society.enabled && engaged(unit)) { // first they finish with the person they are with
        auto& waiting = w.society.releaseAfter;
        if (!std::count(waiting.begin(), waiting.end(), unit)) waiting.push_back(unit);
        return;
    }
    u.incident = kNone;
    if (w.society.enabled) fitToGo(unit); // whoever lies there waiting for an ambulance does not drive on to the next call
    const Vehicle& v = at(w.vehicles, u.vehicle);
    // Crews kept past the end of their shift, and crews of a vehicle that is now damaged, go off duty.
    if (u.crew.empty() || w.now >= u.shiftEnds || v.status != VehicleStatus::InUse) return standDown(unit);
    if (minds()) {
        for (Id p : u.crew)
            if (at(w.people, p).status != PersonStatus::Active) return standDown(unit); // a crew that lost a member is finished
        crewReleased(u);
    }
    setDuty(u, Duty::Standby);
    sendUnit(unit, homeNode(v), UnitStatus::Returning);
}

} // namespace metro
