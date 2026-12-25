// SPDX-License-Identifier: Apache-2.0
// Persistent damage and its eight-stage recovery. Nothing repairs itself: every step costs time, money, materials and crews.
#include "Institutions/Fleet.h"
#include "Physics/DamageModel.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr double kDailyCrewCost = 2400;
constexpr double kInsuredShare = 0.7; ///< part of the bill for private buildings that owners and insurers pay
constexpr double kMinorRoad = 0.35;   ///< road damage up to this level leaves one lane open
} // namespace

Id Simulation::addDamage(TargetKind kind, Id target, double severity, Id incident) {
    severity = clamp01(severity);
    if (severity < 0.04) return kNone;
    Rng& r = rng(Stream::Recovery);
    Damage d;
    d.id = sizeOf(w.damages);
    d.kind = kind;
    d.target = target;
    d.severity = severity;
    d.incident = incident;
    d.reached.fill(-1);
    d.reached[0] = w.now;
    const Tuning& tune = w.scenario.tuning;
    switch (kind) {
    case TargetKind::Road: {
        const Edge& e = at(w.edges, target);
        const bool structure = e.kind == RoadKind::Bridge || e.kind == RoadKind::Tunnel;
        const Node &a = at(w.nodes, e.from), &b = at(w.nodes, e.to);
        d.x = (a.x + b.x) / 2;
        d.y = (a.y + b.y) / 2;
        d.label = e.name;
        d.closesRoad = severity > (structure ? 0.2 : kMinorRoad);
        d.labour = 2 + severity * (structure ? 420 : 45);
        d.materials = severity * (structure ? 900 : 120);
        break;
    }
    case TargetKind::Building: {
        const Building& b = at(w.buildings, target);
        d.x = b.x;
        d.y = b.y;
        d.label = b.name;
        d.replacement = physics::combine(1 - b.condition, severity) > 0.85;
        d.labour = 1 + severity * (6 + 14 * std::sqrt(b.value / 1e6)) * (d.replacement ? 2.2 : 1);
        d.materials = severity * (4 + 9 * std::sqrt(b.value / 1e6)) * (d.replacement ? 2.2 : 1);
        break;
    }
    case TargetKind::Vehicle: {
        const Vehicle& v = at(w.vehicles, target);
        if (v.status >= VehicleStatus::AwaitingRepair) return kNone; // already out of service
        const Node& n = at(w.nodes, at(w.buildings, v.home).node);
        d.x = n.x;
        d.y = n.y;
        d.label = v.callsign;
        d.replacement = severity > 0.85;
        d.labour = 1 + severity * 14;
        d.materials = severity * 0.6;
        break;
    }
    default: {
        const Edge& e = at(w.edges, target);
        const double f = r.range(0.2, 0.8);
        d.x = lerp(at(w.nodes, e.from).x, at(w.nodes, e.to).x, f);
        d.y = lerp(at(w.nodes, e.from).y, at(w.nodes, e.to).y, f);
        d.label = "Street furniture, " + e.name;
        d.labour = 0.5 + severity;
        d.materials = 0.4 * severity;
    }
    }
    d.labour *= tune.repairDuration;
    d.cost = (d.labour * kDailyCrewCost + d.materials * tune.materialPrice) * tune.repairCost;
    if (kind == TargetKind::Building && at(w.buildings, target).agency == kNone) d.cost *= 1 - kInsuredShare;
    if (kind == TargetKind::Vehicle && d.replacement) d.cost = vehiclePrice(at(w.vehicles, target).kind);
    applyDamageEffect(d);
    w.damages.push_back(d);
    schedule(w.now + static_cast<SimTime>(r.range(1, 6) * kHour), EventType::RecoveryStep, d.id);
    return d.id;
}

void Simulation::applyDamageEffect(Damage& d) {
    const std::string note =
        "Day " + std::to_string(w.now / kDay) + ": damaged (" + std::to_string(static_cast<int>(d.severity * 100)) + "%)";
    if (d.kind == TargetKind::Road) {
        Edge& e = at(w.edges, d.target);
        e.condition = std::max(0.02, e.condition * (1 - d.severity));
        if (d.closesRoad) closeEdge(d.target);
    } else if (d.kind == TargetKind::Building) {
        Building& b = at(w.buildings, d.target);
        b.condition = std::max(0.0, 1 - physics::combine(1 - b.condition, d.severity));
        b.history.push_back(note);
    } else if (d.kind == TargetKind::Vehicle) {
        Vehicle& v = at(w.vehicles, d.target);
        v.condition = std::max(0.0, v.condition * (1 - d.severity));
        v.status = d.replacement ? VehicleStatus::WrittenOff : VehicleStatus::AwaitingRepair;
        v.history.push_back(note + (d.replacement ? ", written off" : ""));
    }
}

/// Timed stages: discovery, assessment and final inspection. Funding and construction are handled once a day.
void Simulation::recoveryStep(Id id) {
    Damage& d = at(w.damages, id);
    Rng& r = rng(Stream::Recovery);
    if (d.stage == RecoveryStage::Occurred) {
        d.stage = RecoveryStage::Recorded;
        const double days =
            d.kind == TargetKind::Vehicle || d.kind == TargetKind::Prop ? r.range(0.3, 1.5) : r.range(1, 4) + 8 * d.severity;
        schedule(w.now + static_cast<SimTime>(days * kDay), EventType::RecoveryStep, id);
        if (d.closesRoad || d.severity > 0.4)
            log(LogCategory::Recovery, d.severity > 0.6 ? 2 : 1,
                "Damage recorded: " + d.label + (d.closesRoad ? " is closed." : "."), kNone, d.incident);
    } else if (d.stage == RecoveryStage::Recorded) {
        d.stage = RecoveryStage::Assessed;
        d.cost *= r.range(0.85, 1.3); // the survey replaces the first estimate
    } else if (d.stage == RecoveryStage::Inspection) {
        if (d.reworks < 2 && r.chance(0.08)) {
            ++d.reworks;
            d.stage = RecoveryStage::Authorised; // needs a crew again
            d.done = d.labour * 0.85;
            log(LogCategory::Recovery, 1, "Inspection of " + d.label + " finds defects; work resumes.", kNone, d.incident);
            return;
        }
        d.stage = RecoveryStage::Reopened;
        restore(d);
    }
    d.reached[idx(d.stage)] = w.now;
}

void Simulation::restore(Damage& d) {
    const std::string note = "Day " + std::to_string(w.now / kDay) + ": repaired";
    if (d.kind == TargetKind::Road) {
        at(w.edges, d.target).condition = std::max(at(w.edges, d.target).condition, 0.95);
        if (d.closesRoad) openEdge(d.target);
    } else if (d.kind == TargetKind::Building) {
        Building& b = at(w.buildings, d.target);
        b.condition = std::min(1.0, d.replacement ? 1.0 : std::max(b.condition, 0.0) + d.severity);
        b.history.push_back(note + (d.replacement ? " (rebuilt)" : ""));
    } else if (d.kind == TargetKind::Vehicle) {
        Vehicle& v = at(w.vehicles, d.target);
        v.condition = std::max(v.condition, 0.85);
        v.status = VehicleStatus::Available;
        v.history.push_back(note);
    }
    if (d.closesRoad || d.severity > 0.4)
        log(LogCategory::Recovery, 1,
            d.label + (d.closesRoad ? " reopens" : " is back in service") + " after " +
                std::to_string((w.now - d.reached[0]) / kDay) + " days.",
            kNone, d.incident);
}

void Simulation::recoveryDay() {
    Rng& r = rng(Stream::Recovery);
    w.recoveryFunds += w.recoveryAnnual / kDaysPerYear;
    if (w.now / kDay % 7 == 0)
        w.materials = std::min(w.materials + w.scenario.tuning.materialsPerWeek, w.scenario.tuning.materialsPerWeek * 12);

    // Queue: the Director's priorities first, then closures and public facilities, then by how long each has waited.
    std::vector<std::pair<double, Id>> queue;
    for (const auto& d : w.damages) {
        if (d.stage < RecoveryStage::Assessed || d.stage > RecoveryStage::Reconstructing) continue;
        double u = 5.0 * d.priority + (d.closesRoad ? 2.0 : 0) + d.severity;
        if (d.kind == TargetKind::Building && at(w.buildings, d.target).agency != kNone) u += 1.5;
        if (d.kind == TargetKind::Vehicle) u += 1;
        u += 0.02 * static_cast<double>(w.now - d.reached[0]) / kDay;
        queue.push_back({-u, d.id});
    }
    std::sort(queue.begin(), queue.end());

    const bool foul = w.weather == Weather::Storm || w.weather == Weather::Snow;
    for (const auto& [key, id] : queue) {
        Damage& d = at(w.damages, id);
        const bool vehicle = d.kind == TargetKind::Vehicle;
        if (d.stage == RecoveryStage::Assessed) {
            // Work starts when a first instalment is available. Agencies pay for their own vehicles and may overdraw to keep them
            // running.
            const double instalment = vehicle && d.replacement ? d.cost : d.cost * 0.2;
            if (vehicle) {
                Agency& ag = at(w.agencies, at(w.vehicles, d.target).agency);
                const double overdraft = w.securityEnvelope * ag.budgetShare / 12;
                if (ag.balance + overdraft < instalment && d.priority == 0) continue;
            } else if (w.recoveryFunds < instalment) {
                continue;
            }
            d.stage = RecoveryStage::Authorised;
            d.reached[idx(d.stage)] = w.now;
        } else if (d.stage == RecoveryStage::Authorised) {
            if (vehicle && d.replacement) {
                Agency& ag = at(w.agencies, at(w.vehicles, d.target).agency);
                ag.balance -= d.cost;
                ag.spentFleet += d.cost;
                d.paid = d.cost;
                d.stage = RecoveryStage::Contracted;
                d.reached[idx(d.stage)] = w.now;
                schedule(w.now + 45 * kDay, EventType::VehicleDelivery, ag.id, static_cast<Id>(at(w.vehicles, d.target).kind));
                continue;
            }
            for (int c = 0; c < sizeOf(w.contractors); ++c) {
                Contractor& k = at(w.contractors, c);
                const bool able = vehicle ? k.vehicles : d.kind == TargetKind::Building ? k.buildings : k.roads;
                if (!able || k.busy >= k.crews) continue;
                d.crews = std::min(k.crews - k.busy, d.labour > 150 ? 4 : d.labour > 40 ? 2 : 1);
                k.busy += d.crews;
                d.contractor = c;
                d.stage = RecoveryStage::Contracted;
                d.reached[idx(d.stage)] = w.now;
                break;
            }
        } else if (d.stage == RecoveryStage::Contracted) {
            if (vehicle && d.replacement) continue; // waiting for delivery
            if (w.materials < std::min(d.materials * 0.1, 40.0)) continue;
            d.stage = RecoveryStage::Reconstructing;
            d.reached[idx(d.stage)] = w.now;
            if (vehicle) at(w.vehicles, d.target).status = VehicleStatus::InRepair;
            if (d.closesRoad || d.severity > 0.5)
                log(LogCategory::Recovery, 0, at(w.contractors, d.contractor).name + " starts work on " + d.label + ".", kNone,
                    d.incident);
        } else {
            Contractor& k = at(w.contractors, d.contractor);
            double work =
                std::min(d.crews * k.productivity * (foul && !vehicle ? 0.4 : 1.0) * r.range(0.8, 1.1), d.labour - d.done);
            const double share = d.labour > 0 ? work / d.labour : 1;
            const double tonnes = share * d.materials, bill = share * d.cost;
            double& purse = vehicle ? at(w.agencies, at(w.vehicles, d.target).agency).balance : w.recoveryFunds;
            if (tonnes > w.materials || (!vehicle && bill > purse))
                continue; // the site stands idle until supplies or money arrive
            w.materials -= tonnes;
            purse -= bill;
            d.paid += bill;
            d.done += work;
            if (vehicle)
                at(w.agencies, at(w.vehicles, d.target).agency).spentFleet += bill;
            else
                w.recoverySpent += bill;
            if (d.done < d.labour - 1e-9) continue;
            k.busy -= d.crews;
            d.crews = 0;
            ++k.completed;
            d.stage = RecoveryStage::Inspection;
            d.reached[idx(d.stage)] = w.now;
            schedule(w.now + static_cast<SimTime>((vehicle || d.kind == TargetKind::Prop ? 0.2 : r.range(1, 5)) * kDay),
                     EventType::RecoveryStep, id);
        }
    }
}

} // namespace metro
