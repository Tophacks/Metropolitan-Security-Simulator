// SPDX-License-Identifier: Apache-2.0
// Agencies as institutions: creation, money, fleet replacement, reforms and requests to the Director. The structure is in
// Organisation.cpp, the working day in Operations.cpp and careers in Personnel.cpp.
#include "Establishment/Establishment.h"
#include "Institutions/Fleet.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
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
        for (const auto& b : w.buildings)
            if (b.agency == ag.id) ag.facilities.push_back(b.id);
        organise(ag, a);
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
            createPerson(ag, age, experience, rankAt(ag, q));
        }
        for (const auto& f : w.scenario.agencies[i].fleet)
            for (int k = 0; k < f.second; ++k)
                createVehicle(ag, static_cast<VehicleKind>(indexOfName(kVehicleKindNames, f.first)));
    }
}

Id Simulation::createVehicle(Agency& ag, VehicleKind kind) {
    Vehicle v;
    v.id = sizeOf(w.vehicles);
    v.agency = ag.id;
    v.kind = kind;
    v.condition = w.now == 0 ? rng(Stream::Institutions).range(0.7, 1.0) : 1.0;
    v.home = at(ag.facilities, static_cast<Id>(ag.vehicles.size() % ag.facilities.size()));
    v.callsign = ag.shortName + "-" + std::to_string(ag.vehicles.size() + 1);
    v.lastService = w.now - (w.now == 0 ? v.id * 7 % 60 * kDay : 0); // services are staggered from the start
    v.history.push_back("Day " + std::to_string(w.now / kDay) + ": entered service");
    ag.vehicles.push_back(v.id);
    w.vehicles.push_back(v);
    if (!parking_->spaces.empty()) { // while a new city is being built, settle() places everything
        Vehicle& stored = w.vehicles.back();
        if (isAircraft(kind)) return baseAircraft(stored), v.id;
        assignBay(stored);
        const Id node = homeNode(stored), space = isVessel(kind) ? kNone : findSpace(stored, stored.home, node, true);
        putVehicle(stored, space == kNone ? kerbAt(node, kNone, vehicleLength(kind)) : Place{PlaceKind::Space, space});
    }
    return v.id;
}

int Simulation::headcount(const Agency& ag) const {
    int n = 0;
    for (const auto& p : w.people) n += p.agency == ag.id && p.status < PersonStatus::Retired;
    return n;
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

void Simulation::agencyMonth(Agency& ag) {
    runningCosts(ag);
    // Vehicles age between services; worn-out ones are replaced.
    for (Id id : ag.vehicles) {
        Vehicle& v = at(w.vehicles, id);
        if (v.status >= VehicleStatus::AwaitingRepair) continue; // damage is mended by Recovery, not by routine care
        v.condition = std::max(0.05, v.condition - 0.012);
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
    MonthRecord rec;
    rec.month = static_cast<int>(w.now / kDay / kDaysPerMonth);
    for (const auto& p : w.people) {
        if (p.agency != ag.id || p.status >= PersonStatus::Retired) continue;
        ++rec.strength;
        rec.morale += p.morale;
        rec.skill += p.skill;
    }
    if (rec.strength) rec.morale /= rec.strength, rec.skill /= rec.strength;
    rec.resolved = m.resolved;
    rec.expired = m.expired;
    rec.reputation = ag.reputation;
    rec.command = commandMean(ag);
    rec.responseMinutes = m.responses ? m.responseSeconds / m.responses / 60 : 0;
    rec.backlog = ag.backlog;
    rec.balance = ag.balance;
    ag.record.push_back(rec);
    ag.monthStats = {};
}

Simulation::PolicyCosts Simulation::policyCosts(const Agency& ag) const {
    const int people = headcount(ag);
    const double payroll = people * w.scenario.tuning.monthlyWage;
    return {payroll * 0.04 * effectOf(ag, Policy::TrainingInvestment), payroll * 0.05 * effectOf(ag, Policy::StaffWelfare),
            people * 120.0 * (0.6 + 0.4 * effectOf(ag, Policy::Preparedness))};
}

double Simulation::policySpending(const Agency& ag) const {
    const PolicyCosts c = policyCosts(ag);
    return ag.balance > 0 ? c.training + c.welfare + c.equipment : 0;
}

void Simulation::runningCosts(Agency& ag) {
    const auto pay = [&](double& account, double cost) {
        account += cost;
        ag.balance -= cost;
    };
    // Waste is what weak administration costs: duplicated orders, late invoices, idle stock.
    pay(ag.spentOverhead, headcount(ag) * w.scenario.tuning.monthlyWage * 0.08 * (1.1 - commandOf(ag, Branch::Administration)));
    const bool solvent = ag.balance > 0; // an overdrawn agency stops everything it can postpone
    const PolicyCosts c = policyCosts(ag);
    if (solvent) {
        pay(ag.spentTraining, c.training);
        pay(ag.spentWelfare, c.welfare);
        pay(ag.spentEquipment, c.equipment);
    }
    // Preparedness pays for equipment. What is bought, and how it wears, is up to the establishment's registry.
    est::Establishment(*this).maintainStock(ag, solvent ? c.equipment : 0);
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
    if (r.kind == RequestKind::Emergency) emergencyDecided(r, approve, by);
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

void Simulation::scrap(Id vehicle) {
    Vehicle& v = at(w.vehicles, vehicle);
    haltVehicle(vehicle);
    putVehicle(v, {});
    if (v.bay != kNone && at(reserved_, v.bay) == vehicle) at(reserved_, v.bay) = kNone;
    v.bay = kNone;
    v.status = VehicleStatus::WrittenOff;
    auto& fleet = w.aviation.fleet;
    fleet.erase(std::remove_if(fleet.begin(), fleet.end(), [&](const Aircraft& a) { return a.vehicle == vehicle; }), fleet.end());
    w.towQueue.erase(std::remove(w.towQueue.begin(), w.towQueue.end(), vehicle), w.towQueue.end());
    v.history.push_back("Day " + std::to_string(w.now / kDay) + ": scrapped");
}

void Simulation::vehicleDelivery(Id agency, int kind) {
    if (agency == kNone) { // `kind` is a private car that was written off; its owner buys another
        const Vehicle old = at(w.vehicles, kind);
        scrap(kind);
        Rng r{w.seed ^ static_cast<uint64_t>(kind + 1) * 0xD1B54A32D192ED03ull};
        giveCar(old.owner != kNone ? at(w.civilians, old.owner).body : at(w.people, old.ownerOfficer).body, old.home, old.owner,
                old.ownerOfficer, r);
        for (auto& d : w.damages)
            if (d.kind == TargetKind::Vehicle && d.target == kind && d.stage == RecoveryStage::Contracted)
                d.stage = RecoveryStage::Reopened, d.hits.clear(), d.done = d.labour,
                d.reached[idx(RecoveryStage::Reopened)] = w.now;
        return;
    }
    Agency& ag = at(w.agencies, agency);
    // The dealer takes the old one away, which frees its bay.
    for (Id old : ag.vehicles)
        if (const Vehicle& o = at(w.vehicles, old); o.status == VehicleStatus::WrittenOff && o.place.kind != PlaceKind::None &&
                                                    static_cast<int>(o.kind) == kind && o.unit == kNone) {
            scrap(old);
            break;
        }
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
