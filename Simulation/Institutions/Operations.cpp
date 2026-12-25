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
constexpr bool minimumCrewing(VehicleKind k) { return k != VehicleKind::UnmarkedCar && k != VehicleKind::ArmouredResponse; }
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
        if (v.status != VehicleStatus::Available) continue;
        if (v.metres - v.servicedAt < kServiceMetres && w.now - v.lastService < kServiceInterval) continue;
        if (!r.chance(0.1 + 0.6 * care)) continue; // put off until another day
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
    const int shift = static_cast<int>((w.now % kDay / kHour + 2) / 8 % 3); // 22:00 night, 06:00 day, 14:00 evening
    const int day = static_cast<int>(w.now / kDay);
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
        const bool rostered = p.shift == shift && (day + p.id) % 7 < 5;
        const bool overtime = !rostered && p.fatigue < 0.35 && r.chance(0.12 * effectOf(ag, Policy::OvertimeUse));
        if ((!rostered && !overtime) || !willing(p, overtime)) continue;
        if (overtime) at(w.agencies, p.agency).balance -= w.scenario.tuning.monthlyWage / 20 * 1.5;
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
            int bestScore = -1;
            for (size_t i = 0; i < crew.size(); ++i) {
                if (!suits(crew[i], k, true) && !suits(crew[i], k, false)) continue;
                const int score = 2 * suits(crew[i], k, true) + (at(w.people, crew[i]).district == district) +
                                  est::Establishment(*this).seated(crew[i], v.id);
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
            if (c.status != VehicleStatus::Available) continue;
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
                const double share = (fielded[k] + 0.5) / owned[k];
                if (share < best && crewSize(static_cast<VehicleKind>(k)) <= free[k]) best = share, pick = i;
            }
            if (pick == pool.size()) break;
            Vehicle& v = at(w.vehicles, pool[pick]);
            pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(pick));
            ++fielded[idx(v.kind)];
            ++crews;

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
            u.agency = ag.id;
            u.vehicle = v.id;
            u.node = homeNode(v);
            u.duty = Duty::Briefing;
            u.dutySince = u.shiftStart = w.now;
            u.shiftEnds = endOfShift(w.now);
            const Id district = at(w.buildings, v.home).district;
            for (int k = 0; k < crewSize(v.kind); ++k) {
                u.crew.push_back(take(v, district));
                at(w.people, u.crew.back()).unit = uid;
            }
            v.status = VehicleStatus::InUse;
            v.unit = uid;
            u.kit = 0.85 * est::crewReadiness(*this, uid); // before the crew has checked what it carries
            u.briefing = briefing;                         // counts only once the crew has heard all of it; see dutyDone
            planPatrol(uid, 12, 20);
            if (minds())
                for (size_t k = 1; k < u.crew.size(); ++k) think(u.crew[k], 5 * kMinute);
        }
        deskShift(ag, crew, crews);
        if (minds())
            for (Id p : crew) think(p, 5 * kMinute);
    }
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
        ag.balance -= w.scenario.tuning.monthlyWage / 20 * 1.5;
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
    Agency& ag = at(w.agencies, u.agency);
    setDuty(u, Duty::Standby);
    stopMover(u.mover);
    u.mover = kNone;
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
    u.crew.clear();
    if (u.vehicle != kNone) {
        Vehicle& v = at(w.vehicles, u.vehicle);
        v.unit = kNone;
        if (v.status == VehicleStatus::InUse) v.status = VehicleStatus::Available;
    }
    u.vehicle = kNone;
    u.incident = kNone;
    u.status = UnitStatus::OffDuty;
}

void Simulation::leaveCrew(Id person) {
    Person& p = at(w.people, person);
    if (p.unit == kNone) return;
    Unit& u = at(w.units, p.unit);
    if (u.incident == kNone) return standDown(u.id);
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
}

// --- During a shift ---------------------------------------------------------------------------------------------------------

void Simulation::sendUnit(Id unit, Id node, UnitStatus status) {
    Unit& u = at(w.units, unit);
    if (u.mover != kNone) { // redirect from the nearer end of the current road
        const Mover& m = at(w.movers, u.mover);
        u.node = m.node;
        if (!m.path.empty() && m.step < static_cast<int>(m.path.size()) && (w.now - m.entered) * 2 > m.leaves - m.entered) {
            const Edge& e = at(w.edges, at(m.path, m.step));
            u.node = e.from == m.node ? e.to : e.from;
        }
        stopMover(u.mover);
    }
    u.status = status;
    if (minds() && status == UnitStatus::Responding) crewSent(u);
    const Id vehicle = u.vehicle, from = u.node;
    const bool water = isVessel(at(w.vehicles, vehicle).kind), urgent = status == UnitStatus::Responding;
    // Call handling and turnout: crews already on the road leave sooner; preparedness and a good dispatch desk shorten both.
    SimTime delay = 0;
    if (urgent) {
        const Agency& ag = at(w.agencies, u.agency);
        delay = static_cast<SimTime>(rng(Stream::Dispatch).range(60, u.mover != kNone ? 120 : 240) *
                                     (1.3 - 0.6 * effectOf(ag, Policy::Preparedness)) * (1.35 - 0.65 * ag.dispatchQuality));
    }
    u.mover = kNone;
    const Id mover = startMover(MoverKind::Unit, unit, from, node, TravelMode::Drive, urgent ? 1.8 : 1.0, water, urgent, delay);
    at(w.units, unit).mover = mover;
    double metres = 0;
    for (Id e : at(w.movers, mover).path) metres += at(w.edges, e).length;
    Vehicle& v = at(w.vehicles, vehicle);
    v.metres += metres;
    v.condition = std::max(0.05, v.condition - metres * 2e-8);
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
    if (u.mover != kNone || u.incident != kNone) return;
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
    if (minds() && home && mind(u.crew[0]).mode == DutyMode::Aftercare && mind(u.crew[0]).activity != Activity::Return)
        enter(u.crew[0], DutyMode::Station, Activity::Desk);
    if (!u.hadBreak && w.now - u.shiftStart >= 3 * kHour + u.id % 4 * 30 * kMinute) return stay(Duty::Break, 30, 30); // staggered
    const bool visit = !isVessel(kind) && r.chance(0.2 * effectOf(ag, Policy::CommunityEngagement));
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
        return;
    }
    if (u.status == UnitStatus::Returning) {
        u.status = UnitStatus::Station;
        if (minds()) {
            if (mind(u.crew[0]).mode == DutyMode::Field)
                finishActivity(u.crew[0]), enter(u.crew[0], DutyMode::Station, Activity::Desk);
            for (size_t k = 1; k < u.crew.size(); ++k) {
                if (mind(u.crew[k]).mode == DutyMode::Field) enter(u.crew[k], DutyMode::Station, Activity::Desk);
                think(u.crew[k], 5 * kMinute);
            }
        }
    }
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
    u.incident = kNone;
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
