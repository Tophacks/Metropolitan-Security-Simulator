// SPDX-License-Identifier: Apache-2.0
// Agencies run themselves: shifts, patrols, recruitment, promotion, retirement, training and procurement need no player input.
#include "World/Simulation.h"
#include "Institutions/Fleet.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr const char* kRanks[] = {"constable", "sergeant", "inspector", "superintendent"};
constexpr double kRankShare[] = {1.0, 0.2, 0.08, 0.03}; ///< posts per head for each rank
constexpr double kReformCost[] = {180000, 420000, 260000, 150000};
constexpr int kReformMonths[] = {8, 10, 6, 5};

std::string money(double v) {
    std::string digits = std::to_string(static_cast<int64_t>(std::llround(v)));
    for (int i = static_cast<int>(digits.size()) - 3; i > (digits[0] == '-' ? 1 : 0); i -= 3)
        digits.insert(static_cast<size_t>(i), ",");
    return digits;
}
} // namespace

void Simulation::createAgencies() {
    double total = 0;
    for (const auto& a : w.scenario.agencies) total += a.annualBudget;
    w.securityEnvelope = total;

    for (const auto& a : w.scenario.agencies) {
        Agency ag;
        ag.id = sizeOf(w.agencies);
        ag.key = a.key;
        ag.name = a.name;
        ag.shortName = a.shortName.empty() ? a.name : a.shortName;
        ag.colour = a.colour;
        for (const auto& c : a.capabilities) at(ag.can, indexOfName(kCapabilityNames, c)) = true;
        ag.jurisdiction = a.jurisdiction;
        ag.legalAuthority = a.legalAuthority;
        ag.legalLimits = a.legalLimits;
        ag.authorisedStrength = a.strength;
        ag.patrolShare = a.patrolShare;
        ag.budgetShare = total > 0 ? a.annualBudget / total : 0;
        ag.balance = a.annualBudget / 12;
        ag.directive.fill(0.5);
        for (const auto& p : a.policies) at(ag.directive, indexOfName(kPolicyNames, p.first)) = clamp01(p.second);
        ag.effective = ag.directive;
        ag.cooperation.assign(w.scenario.agencies.size(), 0.5);
        ag.positions = {
            {"Chief", kNone, false, 0}, {"Deputy, Operations", kNone, false, 0}, {"Deputy, Administration", kNone, false, 0}};
        for (const auto& b : w.buildings)
            if (b.agency == ag.id) ag.facilities.push_back(b.id);
        w.agencies.push_back(std::move(ag));
    }

    Rng& r = rng(Stream::Institutions);
    for (size_t i = 0; i < w.agencies.size(); ++i) {
        Agency& ag = w.agencies[i];
        ag.culture = r.range(0.55, 0.75);
        ag.reputation = r.range(0.55, 0.7);
        for (int p = 0; p < ag.authorisedStrength; ++p) {
            const double age = r.range(23, 57);
            const double experience = std::max(0.5, (age - 22) * r.range(0.4, 0.95));
            const double q = (p + 0.5) / ag.authorisedStrength;
            createPerson(ag, age, experience, q < kRankShare[3] ? 3 : q < kRankShare[3] + kRankShare[2] ? 2 : q < 0.31 ? 1 : 0);
        }
        for (const auto& f : w.scenario.agencies[i].fleet)
            for (int k = 0; k < f.second; ++k)
                createVehicle(ag, static_cast<VehicleKind>(indexOfName(kVehicleKindNames, f.first)));
    }
}

Id Simulation::createPerson(Agency& ag, double age, double experience, int rank) {
    Rng& r = rng(Stream::Institutions);
    Person p;
    p.id = sizeOf(w.people);
    p.agency = ag.id;
    p.name = makeName(r);
    p.rank = rank;
    p.shift = p.id % 3;
    p.ageYears = age;
    p.experience = experience;
    p.hired = w.now - static_cast<SimTime>(experience * kDaysPerYear) * kDay;
    p.lastPromotion = p.hired;
    p.skill = clamp01(r.normal(0.42, 0.1) + std::min(experience, 20.0) * 0.015);
    p.integrity = clamp01(r.normal(0.8, 0.1));
    p.morale = clamp01(r.normal(0.62, 0.1));
    w.people.push_back(p);
    if (minds()) createOfficer(p.id);
    return p.id;
}

Id Simulation::createVehicle(Agency& ag, VehicleKind kind) {
    Vehicle v;
    v.id = sizeOf(w.vehicles);
    v.agency = ag.id;
    v.kind = kind;
    v.condition = w.now == 0 ? rng(Stream::Institutions).range(0.7, 1.0) : 1.0;
    v.home = at(ag.facilities, static_cast<Id>(ag.vehicles.size() % ag.facilities.size()));
    v.callsign = ag.shortName + "-" + std::to_string(ag.vehicles.size() + 1);
    v.history.push_back("Day " + std::to_string(w.now / kDay) + ": entered service");
    ag.vehicles.push_back(v.id);
    w.vehicles.push_back(v);
    return v.id;
}

int Simulation::headcount(const Agency& ag) const {
    int n = 0;
    for (const auto& p : w.people) n += p.agency == ag.id && p.status < PersonStatus::Retired;
    return n;
}
bool Simulation::holdsPost(const Person& p) const {
    if (p.official == kNone) return false;
    for (const auto& q : at(w.agencies, p.agency).positions)
        if (q.holder == p.official) return true;
    return false;
}
int Simulation::vehiclesReady(const Agency& ag) const {
    int n = 0;
    for (Id v : ag.vehicles) n += at(w.vehicles, v).status <= VehicleStatus::InUse;
    return n;
}
bool Simulation::reformed(const Agency& ag, Reform k) const {
    for (const auto& r : ag.reforms)
        if (r.kind == k && r.complete) return true;
    return false;
}

// --- Shifts and units -------------------------------------------------------------------------------------------------------

void Simulation::shiftChange() {
    const int shift = static_cast<int>((w.now % kDay / kHour + 2) / 8 % 3); // 22:00 night, 06:00 day, 14:00 evening
    const int day = static_cast<int>(w.now / kDay);
    for (auto& u : w.units)
        if (u.status != UnitStatus::OffDuty && u.incident == kNone) standDown(u.id);
    if (minds())
        for (const auto& p : w.people)
            if (p.unit == kNone) shiftEnd(p.id);

    // People free for this shift, by agency. Office holders command and do not crew vehicles.
    std::vector<std::vector<Id>> ready(w.agencies.size());
    Rng& r = rng(Stream::Institutions);
    for (auto& p : w.people) {
        if (p.status != PersonStatus::Active || p.unit != kNone || holdsPost(p) || p.fatigue > 0.92) continue;
        const Agency& ag = at(w.agencies, p.agency);
        const bool rostered = p.shift == shift && (day + p.id) % 7 < 5;
        const bool overtime = !rostered && p.fatigue < 0.35 && r.chance(0.12 * effectOf(ag, Policy::OvertimeUse));
        if (!rostered && !overtime) continue;
        if (minds()) {
            // Extra shifts are offered, not ordered; and nobody who is unwell is sent out.
            const Officer& o = officer(p.id);
            if (o.mode != DutyMode::OffDuty || o.health < 0.35) continue;
            if (overtime && p.morale + 0.4 * o.trait(Trait::Conscientiousness) < 0.55 + 0.5 * o.stress) continue;
        }
        if (overtime) at(w.agencies, p.agency).balance -= w.scenario.tuning.monthlyWage / 20 * 1.5;
        p.fatigue = std::min(1.0, p.fatigue + (overtime ? 0.22 : 0.12) * (reformed(ag, Reform::ShiftModernisation) ? 0.75 : 1));
        at(ready, p.agency).push_back(p.id);
    }

    for (auto& ag : w.agencies) {
        auto& crew = at(ready, ag.id);
        std::stable_sort(crew.begin(), crew.end(), [&](Id a, Id b) { return at(w.people, a).rank > at(w.people, b).rank; });
        if (minds())
            for (Id p : crew) shiftStart(p);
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
        size_t next = 0;
        while (!pool.empty()) {
            size_t pick = pool.size();
            double best = 2;
            for (size_t i = 0; i < pool.size(); ++i) {
                const size_t k = idx(at(w.vehicles, pool[i]).kind);
                const double share = (fielded[k] + 0.5) / owned[k];
                if (share < best && next + static_cast<size_t>(crewSize(static_cast<VehicleKind>(k))) <= crew.size())
                    best = share, pick = i;
            }
            if (pick == pool.size()) break;
            Vehicle& v = at(w.vehicles, pool[pick]);
            pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(pick));
            ++fielded[idx(v.kind)];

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
            const Building& home = at(w.buildings, v.home);
            u.node = home.node;
            if (isVessel(v.kind)) {
                const auto& water = at(w.districts, home.district).waterNodes;
                if (!water.empty()) u.node = water[water.size() / 2];
            }
            for (int k = 0; k < crewSize(v.kind); ++k) {
                u.crew.push_back(crew[next++]);
                at(w.people, u.crew.back()).unit = uid;
            }
            v.status = VehicleStatus::InUse;
            v.unit = uid;
            planPatrol(uid, 2, 12);
            if (minds())
                for (size_t k = 1; k < u.crew.size(); ++k) think(u.crew[k], 5 * kMinute);
        }
        // Everybody without a vehicle does station work and rests a little.
        for (; next < crew.size(); ++next) {
            at(w.people, crew[next]).fatigue = std::max(0.0, at(w.people, crew[next]).fatigue - 0.05);
            if (minds()) think(crew[next], 5 * kMinute);
        }
    }
}

void Simulation::standDown(Id unit) {
    Unit& u = at(w.units, unit);
    stopMover(u.mover);
    u.mover = kNone;
    for (Id p : u.crew) at(w.people, p).unit = kNone;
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
    // Call handling and turnout: crews already on the road leave sooner; preparedness shortens both.
    SimTime delay = 0;
    if (urgent)
        delay = static_cast<SimTime>(rng(Stream::Dispatch).range(60, u.mover != kNone ? 120 : 240) *
                                     (1.3 - 0.6 * effectOf(at(w.agencies, u.agency), Policy::Preparedness)));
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

void Simulation::patrolNext(Id unit, int chain) {
    Unit& u = at(w.units, unit);
    if (u.chain != chain) return;
    if (u.status != UnitStatus::Station && u.status != UnitStatus::Patrolling) return;
    if (u.mover != kNone || u.incident != kNone) return;
    if (minds()) return leadNext(unit);
    const Agency& ag = at(w.agencies, u.agency);
    Rng& r = rng(Stream::Dispatch);
    const VehicleKind kind = at(w.vehicles, u.vehicle).kind;
    const double patrol = patrols(kind) ? ag.patrolShare * (0.5 + effectOf(ag, Policy::VisiblePatrol)) : 0;
    if (!r.chance(patrol)) {
        u.status = UnitStatus::Station;
        planPatrol(unit, 20, 50);
        return;
    }
    // Patrols drift toward districts where confidence is low, staying mostly near their own station.
    const District* d = &at(w.districts, at(w.buildings, at(w.vehicles, u.vehicle).home).district);
    if (r.chance(0.35)) {
        const District& other = at(w.districts, r.index(sizeOf(w.districts)));
        if (other.confidence < d->confidence || r.chance(0.3)) d = &other;
    }
    const auto& nodes = isVessel(kind) && !d->waterNodes.empty() ? d->waterNodes : d->roadNodes;
    if (isVessel(kind) && d->waterNodes.empty()) {
        planPatrol(unit, 60, 60);
        return;
    }
    sendUnit(unit, at(nodes, r.index(sizeOf(nodes))), UnitStatus::Patrolling);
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
    planPatrol(unit, 3, 15);
}

void Simulation::releaseUnit(Id unit) {
    Unit& u = at(w.units, unit);
    u.incident = kNone;
    const Vehicle& v = at(w.vehicles, u.vehicle);
    // Crews kept past the end of their shift, and crews of a vehicle that is now damaged, go off duty.
    const int shift = static_cast<int>((w.now % kDay / kHour + 2) / 8 % 3);
    if (u.crew.empty() || at(w.people, u.crew[0]).shift != shift || v.status != VehicleStatus::InUse) return standDown(unit);
    if (minds()) {
        for (Id p : u.crew)
            if (at(w.people, p).status != PersonStatus::Active) return standDown(unit); // a crew that lost a member is finished
        crewReleased(u);
    }
    sendUnit(unit, homeNode(u), UnitStatus::Returning);
}

/// Where a unit waits: its station, or the water in front of it.
Id Simulation::homeNode(const Unit& u) const {
    const Vehicle& v = at(w.vehicles, u.vehicle);
    const Building& home = at(w.buildings, v.home);
    const auto& water = at(w.districts, home.district).waterNodes;
    return isVessel(v.kind) && !water.empty() ? water[water.size() / 2] : home.node;
}

void Simulation::personRecovered(Id person) {
    Person& p = at(w.people, person);
    if (p.statusUntil > w.now) return; // extended in the meantime
    if (p.status == PersonStatus::Training) {
        p.skill = clamp01(p.skill + 0.06);
        if (minds()) remember(person, MemoryKind::Trained, 0.4, 0.5);
        log(LogCategory::Agency, 0, p.name + " completes training and joins the " + at(w.agencies, p.agency).shortName + ".",
            p.agency);
    }
    if (p.status == PersonStatus::Training || p.status == PersonStatus::Injured || p.status == PersonStatus::Suspended)
        p.status = PersonStatus::Active;
    if (minds() && p.status == PersonStatus::Active && officer(person).mode == DutyMode::Unavailable)
        enter(person, DutyMode::OffDuty, Activity::None);
}

// --- Personnel --------------------------------------------------------------------------------------------------------------

void Simulation::personnelDay(Agency& ag) {
    const double relief = reformed(ag, Reform::ShiftModernisation) ? 0.17 : 0.13;
    const double target = 0.45 + 0.2 * ag.culture + 0.15 * ag.reputation + (ag.balance > 0 ? 0.08 : -0.12);
    for (auto& p : w.people) {
        if (p.agency != ag.id || p.status >= PersonStatus::Retired) continue;
        p.fatigue = std::max(0.0, p.fatigue - relief);
        p.morale = lerp(p.morale, clamp01(target - 0.2 * p.fatigue), 0.03);
        p.experience += 1.0 / kDaysPerYear;
        p.ageYears += 1.0 / kDaysPerYear;
        p.skill = clamp01(p.skill + 0.00006 * (1 - p.skill));
    }
}

void Simulation::personnelMonth(Agency& ag) {
    Rng& r = rng(Stream::Institutions);
    std::array<int, 4> byRank{};
    int strength = 0;
    for (auto& p : w.people) {
        if (p.agency != ag.id || p.status >= PersonStatus::Retired) continue;
        const bool old =
            minds() ? wantsToRetire(p) : p.ageYears >= 63 || (p.ageYears >= 56 && p.experience >= 25 && r.chance(0.03));
        const bool quits =
            !old && p.official == kNone && p.unit == kNone && r.chance(0.002 + 0.012 * std::max(0.0, 0.5 - p.morale) * 2);
        if ((old || quits) && p.unit == kNone) {
            if (p.official != kNone) {
                for (int k = 0; k < sizeOf(ag.positions); ++k)
                    if (at(ag.positions, k).holder == p.official) vacate(ag, k, "retired");
                at(w.officials, p.official).available = false;
            }
            p.status = old ? PersonStatus::Retired : PersonStatus::Resigned;
            ++ag.stats.left;
            ++ag.monthStats.left;
            log(LogCategory::Agency, 0,
                p.name + (old ? " retires from the " : " resigns from the ") + ag.shortName + " after " +
                    std::to_string(static_cast<int>(p.experience)) + " years.",
                ag.id);
            continue;
        }
        ++strength;
        ++byRank[static_cast<size_t>(p.rank)];
    }

    // Promotion fills vacant posts from the rank below, on merit. Low agency culture lets favouritism in.
    for (int rank = 3; rank >= 1; --rank) {
        const int posts = std::max(1, static_cast<int>(ag.authorisedStrength * kRankShare[rank] + 0.5));
        while (byRank[static_cast<size_t>(rank)] < posts) {
            Person* best = nullptr;
            double bestScore = -1e9;
            for (auto& p : w.people) {
                if (p.agency != ag.id || p.status != PersonStatus::Active || p.rank != rank - 1 || p.experience < rank * 2.5)
                    continue;
                double merit = p.skill + 0.4 * p.integrity + 0.02 * std::min(p.experience, 20.0) + 0.05 * p.commendations -
                               0.15 * p.complaints;
                if (minds()) merit += promotionMerit(p, ag);
                const double score = merit + (1 - ag.culture) * 0.6 * r.uniform();
                if (score > bestScore) bestScore = score, best = &p;
            }
            if (!best) break;
            --byRank[static_cast<size_t>(rank - 1)];
            ++byRank[static_cast<size_t>(rank)];
            best->rank = rank;
            best->lastPromotion = w.now;
            best->morale = clamp01(best->morale + 0.1);
            if (minds()) remember(best->id, MemoryKind::Promoted, 0.6, 0.8);
            ++ag.stats.promoted;
            ++ag.monthStats.promoted;
            log(LogCategory::Agency, 0, best->name + " is promoted to " + kRanks[rank] + " in the " + ag.shortName + ".", ag.id);
        }
    }

    // Recruitment follows vacancies, money and the agency's standing with applicants.
    const int vacancies = ag.authorisedStrength - strength;
    if (vacancies <= 0) return;
    if (ag.balance < 0) {
        log(LogCategory::Agency, 1, ag.shortName + " freezes hiring: the budget is overdrawn.", ag.id);
        return;
    }
    const int applicants = static_cast<int>(r.range(2, 6) * (0.5 + ag.reputation) + ag.authorisedStrength * 0.03);
    const int hired = std::min(vacancies, applicants);
    for (int i = 0; i < hired; ++i) {
        const Id id = createPerson(ag, r.range(21, 33), 0, 0);
        Person& p = at(w.people, id);
        p.status = PersonStatus::Training;
        p.statusUntil = w.now + 90 * kDay;
        if (minds()) enter(id, DutyMode::Unavailable, Activity::None);
        schedule(p.statusUntil, EventType::PersonRecovered, id);
        ag.balance -= 9000;
        ag.spentTraining += 9000;
        ++ag.stats.hired;
        ++ag.monthStats.hired;
    }
    if (hired)
        log(LogCategory::Agency, 0,
            ag.shortName + " admits " + std::to_string(hired) + (hired == 1 ? " recruit" : " recruits") + " to training.", ag.id);
}

void Simulation::agencyMonth(Agency& ag) {
    // Routine fleet care, then replacement of worn-out vehicles.
    for (Id id : ag.vehicles) {
        Vehicle& v = at(w.vehicles, id);
        if (v.status >= VehicleStatus::AwaitingRepair) continue; // damage is mended by Recovery, not by routine care
        v.condition = std::max(0.05, v.condition - 0.012);
        if (v.condition < 0.8 && ag.balance > 0) {
            const double effort = 0.05 * effectOf(ag, Policy::FleetMaintenance);
            const double cost = effort * vehiclePrice(v.kind);
            v.condition = std::min(1.0, v.condition + effort);
            ag.balance -= cost;
            ag.spentFleet += cost;
        }
        if (v.condition < 0.25 && v.status == VehicleStatus::Available && ag.balance > vehiclePrice(v.kind) * 1.2) {
            v.status = VehicleStatus::WrittenOff;
            v.history.push_back("Day " + std::to_string(w.now / kDay) + ": retired, worn out");
            ag.balance -= vehiclePrice(v.kind);
            ag.spentFleet += vehiclePrice(v.kind);
            schedule(w.now + 45 * kDay, EventType::VehicleDelivery, ag.id, static_cast<Id>(v.kind));
            log(LogCategory::Agency, 0, ag.shortName + " orders a replacement for " + v.callsign + ".", ag.id);
        }
    }

    // Reforms finish.
    for (auto& f : ag.reforms) {
        if (f.complete || f.ends > w.now) continue;
        f.complete = true;
        if (f.kind == Reform::TrainingOverhaul)
            for (auto& p : w.people)
                if (p.agency == ag.id) p.skill = clamp01(p.skill + 0.07);
        if (f.kind == Reform::IndependentOversight) ag.culture = clamp01(ag.culture + 0.08);
        if (f.kind == Reform::CommunityProgramme) ag.reputation = clamp01(ag.reputation + 0.05);
        log(LogCategory::Accountability, 1, ag.shortName + " completes its reform: " + kReformNames[idx(f.kind)] + ".", ag.id);
    }

    const AgencyStats& m = ag.monthStats;
    const std::string response =
        m.responses ? std::to_string(static_cast<int>(m.responseSeconds / m.responses / 60 + 0.5)) + " min mean response"
                    : "no responses";
    ag.history.push_back("Month " + std::to_string(w.now / kDay / kDaysPerMonth) + ": " + std::to_string(m.resolved) +
                         " resolved, " + std::to_string(m.expired) + " expired, " + response + ", balance " + money(ag.balance));
    ag.monthStats = {};
}

std::string Simulation::startReform(Agency& ag, Reform kind) {
    for (const auto& f : ag.reforms)
        if (f.kind == kind) return "that reform has already been authorised for " + ag.shortName;
    const double cost = kReformCost[idx(kind)] * std::max(0.3, ag.authorisedStrength / 100.0);
    ag.balance -= cost;
    ag.spentReform += cost;
    ag.reforms.push_back({kind, w.now + kReformMonths[idx(kind)] * kDaysPerMonth * kDay, false});
    log(LogCategory::Accountability, 1,
        "Reform authorised for " + ag.shortName + ": " + kReformNames[idx(kind)] + " (cost " + money(cost) + ").", ag.id);
    return {};
}

// --- Requests to the Director -----------------------------------------------------------------------------------------------

void Simulation::requestsDay() {
    // The city does not wait: requests unanswered for two weeks are settled by the deputy director's office.
    for (auto& r : w.requests) {
        if (!r.open || w.now - r.created < 14 * kDay) continue;
        const Agency& ag = at(w.agencies, r.agency);
        resolveRequest(r,
                       r.kind == RequestKind::Funding ? ag.balance < 0 && r.amount < w.securityEnvelope * 0.02 : ag.balance > 0,
                       "the deputy director");
    }
}

void Simulation::resolveRequest(Request& r, bool approve, const std::string& by) {
    Agency& ag = at(w.agencies, r.agency);
    r.open = false;
    r.resolution = (approve ? "approved by " : "declined by ") + by;
    if (approve && r.kind == RequestKind::Funding) ag.balance += r.amount;
    if (approve && r.kind == RequestKind::Reform) {
        if (std::string problem = startReform(ag, static_cast<Reform>(r.detail)); !problem.empty())
            r.resolution += " (" + problem + ")";
    }
    if (approve && r.kind == RequestKind::Vehicles) {
        ag.balance -= r.amount;
        ag.spentFleet += r.amount;
        schedule(w.now + 45 * kDay, EventType::VehicleDelivery, ag.id, r.detail);
    }
    if (Official* o = chief(ag)) {
        o->directorTrust = clamp01(o->directorTrust + (approve ? 0.05 : -0.05));
        remember(*o, approve ? "request_approved" : "request_declined", approve ? 0.4 : -0.4, 0.6);
    }
    log(LogCategory::Director, 1, ag.shortName + " request " + r.resolution + ": " + r.text, ag.id);
}

void Simulation::vehicleDelivery(Id agency, int kind) {
    Agency& ag = at(w.agencies, agency);
    const Id v = createVehicle(ag, static_cast<VehicleKind>(kind));
    log(LogCategory::Agency, 0, ag.shortName + " takes delivery of " + at(w.vehicles, v).callsign + ".", agency);
    // A delivery may complete a write-off's recovery record.
    for (auto& d : w.damages) {
        if (d.kind != TargetKind::Vehicle || !d.replacement || d.stage != RecoveryStage::Contracted) continue;
        const Vehicle& old = at(w.vehicles, d.target);
        if (old.agency != agency || static_cast<int>(old.kind) != kind) continue;
        d.stage = RecoveryStage::Reopened;
        d.hits.clear();
        d.done = d.labour;
        d.reached[idx(RecoveryStage::Reopened)] = w.now;
        break;
    }
}

} // namespace metro
