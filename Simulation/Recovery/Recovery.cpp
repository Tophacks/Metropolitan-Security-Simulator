// SPDX-License-Identifier: Apache-2.0
// Persistent damage and its eight-stage recovery. Nothing repairs itself: every step costs time, money, materials and crews.
#include "Institutions/Fleet.h"
#include "World/Simulation.h"
#include "World/Street.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr double kRoadworthy = 0.3;   ///< an agency keeps a vehicle on the road with less damage than this
constexpr double kOwnWorkshop = 0.45; ///< and mends up to this much itself; more is work for a contractor
constexpr double kDailyCrewCost = 2400;
constexpr double kInsuredShare = 0.7; ///< part of the bill for private buildings that owners and insurers pay
constexpr double kSlight = 0.04;      ///< anything less is not worth a record, and walls that lost less need no structural work
constexpr double kRestart = 0.1;      ///< share of a job that must be affordable before a crew returns to an unfinished site

bool isOpen(const Damage& d) { return d.stage != RecoveryStage::Reopened; }
bool onRoad(TargetKind k) { return k == TargetKind::Road || k == TargetKind::Prop; }

void mergeHits(std::vector<Hit>& into, const std::vector<Hit>& fresh) {
    for (const Hit& h : fresh) {
        const auto at_ = std::lower_bound(into.begin(), into.end(), h.cell, [](const Hit& a, int cell) { return a.cell < cell; });
        if (at_ == into.end() || at_->cell != h.cell) {
            into.insert(at_, h);
            continue;
        }
        at_->skin = physics::combine(at_->skin, h.skin);
        at_->body = physics::combine(at_->body, h.body);
    }
}
} // namespace

int Simulation::cellsOf(TargetKind kind, Id target) const {
    switch (kind) {
    case TargetKind::Building:
        return facade(at(w.buildings, target)).grid().cells();
    case TargetKind::Vehicle:
        return physics::kVehicleGrid.cells();
    case TargetKind::Road:
        return physics::kRoadGrid.cells();
    default:
        return at(w.edges, target).kind == RoadKind::Water ? 0
               : at(w.edges, target).points.empty()        ? kPropSlotCount
                                                           : sizeOf(at(w.edges, target).props);
    }
}

physics::Material Simulation::materialOf(TargetKind kind, Id target) const {
    if (kind == TargetKind::Vehicle) return physics::Material::Bodywork;
    if (kind == TargetKind::Prop) return physics::Material::Furniture;
    if (kind == TargetKind::Building) {
        const std::string& name = w.scenario.damageModel.facades.of[idx(at(w.buildings, target).kind)];
        return static_cast<physics::Material>(indexOfName(physics::kMaterialNames, name));
    }
    const RoadKind k = at(w.edges, target).kind;
    return k == RoadKind::Bridge || k == RoadKind::Tunnel ? physics::Material::Concrete : physics::Material::Asphalt;
}

Id Simulation::streetInFront(const Building& b) const {
    if (b.street != kNone) return b.street;
    Id best = kNone;
    double nearest = 1e18;
    for (Id id : at(w.nodes, b.node).edges) {
        const Edge& e = at(w.edges, id);
        if (e.kind > RoadKind::Arterial) continue;
        const Node &p = at(w.nodes, e.from), &q = at(w.nodes, e.to);
        const double dx = q.x - p.x, dy = q.y - p.y;
        const double f = clamp01(((b.x - p.x) * dx + (b.y - p.y) * dy) / (dx * dx + dy * dy));
        const double away = std::hypot(p.x + f * dx - b.x, p.y + f * dy - b.y);
        if (away < nearest) nearest = away, best = id;
    }
    return best;
}

/// Share of the target's soundness that its open damage leaves.
double Simulation::openShare(TargetKind kind, Id target, Id except) const {
    double left = 1;
    for (const auto& d : w.damages)
        if (d.kind == kind && d.target == target && d.id != except && isOpen(d)) left *= 1 - d.severity;
    return left;
}

bool Simulation::roadworthy(const Vehicle& v) const {
    if (v.agency == kNone || isAircraft(v.kind) || openShare(TargetKind::Vehicle, v.id) < 1 - kRoadworthy) return false;
    return std::none_of(w.damages.begin(), w.damages.end(), [&](const Damage& d) {
        return d.kind == TargetKind::Vehicle && d.target == v.id && isOpen(d) &&
               (d.cause == DamageCause::Failure || d.replacement);
    });
}

/// Derives what depends on all open records of a target together, so that closing one never mends what another still describes.
void Simulation::refreshTarget(TargetKind kind, Id target) {
    if (kind == TargetKind::Building) {
        Building& b = at(w.buildings, target);
        b.condition = b.sound * openShare(kind, target);
    } else if (kind == TargetKind::Road) {
        bool narrowed = false;
        for (const auto& d : w.damages)
            narrowed |= d.kind == kind && d.target == target && isOpen(d) && !d.closesRoad && d.severity > 0.1;
        at(w.edges, target).blocked = narrowed ? w.scenario.damageModel.laneLoss : 0;
    }
}

/// Where damage begins when nobody says: fires start on any floor, storms take the top, everything else comes from the street.
int Simulation::likelyCell(TargetKind kind, Id target, DamageCause cause, Rng r) const {
    if (kind == TargetKind::Vehicle) return std::max(0, r.between(-1, 3)); // the front twice as often
    if (kind != TargetKind::Building) return r.index(cellsOf(kind, target));
    const Building& b = at(w.buildings, target);
    const physics::Facade f = facade(b);
    int side = r.index(4);
    if (const Id street = streetInFront(b); street != kNone && cause != DamageCause::Weather) {
        const Edge& e = at(w.edges, street);
        const Node &p = at(w.nodes, e.from), &q = at(w.nodes, e.to);
        if (b.street != kNone) { // the wall with the door, in the building's own frame
            const double dx = b.doorX - b.x, dy = b.doorY - b.y, c = std::cos(b.heading), s = std::sin(b.heading);
            const double u = (dx * c + dy * s) / b.width, v = (-dx * s + dy * c) / b.depth;
            side = std::abs(u) > std::abs(v) ? (u > 0 ? 1 : 3) : v > 0 ? 2 : 0;
        } else
            side = std::abs(q.x - p.x) > std::abs(q.y - p.y) ? (p.y < b.y ? 0 : 2) : (p.x > b.x ? 1 : 3);
    }
    int first = 0, count = 1;
    physics::columnsOf(f, side, first, count);
    const int column = first + r.index(count), any = r.index(f.levels);
    const int level = cause == DamageCause::Weather ? f.levels - 1 : cause == DamageCause::Impact ? 0 : any;
    return level * f.grid().around + column;
}

/// Decides which components the blow breaks, and sets the position. Uses its own random numbers, so no other subsystem is
/// disturbed.
void Simulation::shatter(Damage& d, double impulse) const {
    const Rng pick{w.seed ^ static_cast<uint64_t>(d.id + 1) * 0x9E3779B97F4A7C15ull ^ static_cast<uint64_t>(w.now)};
    const DamageModelDef& m = w.scenario.damageModel;
    if (d.cell == kNone) d.cell = likelyCell(d.kind, d.target, d.cause, pick);
    if (d.kind == TargetKind::Building) {
        d.x = at(w.buildings, d.target).x;
        d.y = at(w.buildings, d.target).y;
    } else if (d.kind == TargetKind::Vehicle) {
        double heading;
        vehiclePosition(at(w.vehicles, d.target), d.x, d.y, heading);
    } else {
        const Edge& e = at(w.edges, d.target);
        const StreetPoint p = d.kind == TargetKind::Prop ? propPlace(w, e, d.cell) : roadCell(w, e, d.cell);
        d.x = p.x;
        d.y = p.y;
    }
    if (d.kind == TargetKind::Prop) {
        d.hits.assign(1, Hit{d.cell, d.severity, d.severity});
        return;
    }
    const physics::MaterialDef& body = m.materials.of[idx(materialOf(d.kind, d.target))];
    const auto& skin = d.kind == TargetKind::Road ? body : m.materials.of[idx(physics::Material::Glass)];
    const bool fire = d.cause == DamageCause::Fire;
    const double reach = 1 + d.severity * m.reach * (fire ? 0.6 + body.flammability : 1);
    const physics::Grid grid = d.kind == TargetKind::Building  ? facade(at(w.buildings, d.target)).grid()
                               : d.kind == TargetKind::Vehicle ? physics::kVehicleGrid
                                                               : physics::kRoadGrid;
    d.hits.clear();
    for (const auto& l : physics::fracture(grid, {d.cell, impulse, reach, fire}, skin.toughness, body.toughness, pick))
        d.hits.push_back({l.cell, l.skin, l.body});
}

Id Simulation::addDamage(TargetKind kind, Id target, double severity, Id incident, DamageCause cause, int cell) {
    const physics::Toughness& t = w.scenario.damageModel.materials.of[idx(materialOf(kind, target))].toughness;
    return strike(kind, target, clamp01(severity), physics::impulseFor(t, clamp01(severity)), incident, cause, cell);
}

Id Simulation::addImpact(TargetKind kind, Id target, double impulse, int cell) {
    const auto& materials = w.scenario.damageModel.materials.of;
    double severity = physics::severity(materials[idx(materialOf(kind, target))].toughness, impulse);
    // A blow that the wall shrugs off can still break the windows in it.
    if (severity < kSlight && !onRoad(kind) &&
        physics::severity(materials[idx(physics::Material::Glass)].toughness, impulse) > 0.1)
        severity = kSlight;
    return strike(kind, target, severity, impulse, kNone, DamageCause::Impact, cell);
}

/// Works out the job from the severity and the losses. The survey corrects the cost later.
void Simulation::estimate(Damage& d) {
    const Tuning& tune = w.scenario.tuning;
    const DamageModelDef& m = w.scenario.damageModel;
    const physics::MaterialDef& material = m.materials.of[idx(materialOf(d.kind, d.target))];
    double panes = 0;
    bool structural = d.hits.empty();
    for (const Hit& h : d.hits) panes += h.skin, structural |= h.body >= kSlight;
    switch (d.kind) {
    case TargetKind::Road: {
        const RoadKind k = at(w.edges, d.target).kind;
        const bool structure = k == RoadKind::Bridge || k == RoadKind::Tunnel;
        d.label = at(w.edges, d.target).name;
        d.closesRoad = d.severity > (structure ? m.structureClosure : m.roadClosure);
        d.labour = 2 + d.severity * (structure ? 420 : 45);
        d.materials = d.severity * (structure ? 900 : 120);
        break;
    }
    case TargetKind::Building: {
        const Building& b = at(w.buildings, d.target);
        d.label = b.name;
        if (!structural) { // glaziers, not builders
            d.labour = 0.25 + 0.5 * panes;
            d.materials = 0.05 * panes;
            break;
        }
        const double before = b.sound * openShare(d.kind, d.target, d.id);
        d.replacement = physics::combine(1 - before, d.severity) > 0.85;
        d.labour = 1 + d.severity * (6 + 14 * std::sqrt(b.value / 1e6)) * (d.replacement ? 2.2 : 1);
        d.materials = d.severity * (4 + 9 * std::sqrt(b.value / 1e6)) * (d.replacement ? 2.2 : 1);
        break;
    }
    case TargetKind::Vehicle:
        d.label = at(w.vehicles, d.target).callsign;
        d.replacement = d.severity > 0.85;
        d.labour = 1 + d.severity * 14;
        d.materials = d.severity * 0.6;
        break;
    default:
        d.label = "Street furniture, " + at(w.edges, d.target).name;
        d.labour = 0.5 + d.severity;
        d.materials = 0.4 * d.severity;
    }
    if (structural) d.labour *= material.labour, d.materials *= material.tonnes;
    d.labour *= tune.repairDuration;
    d.cost = (d.labour * kDailyCrewCost + d.materials * tune.materialPrice) * tune.repairCost;
    if (d.kind == TargetKind::Building && at(w.buildings, d.target).agency == kNone) d.cost *= 1 - kInsuredShare;
    if (d.kind == TargetKind::Vehicle && d.replacement) d.cost = vehiclePrice(at(w.vehicles, d.target).kind);
}

Id Simulation::strike(TargetKind kind, Id target, double severity, double impulse, Id incident, DamageCause cause, int cell) {
    if (severity < kSlight) return kNone;
    Rng& r = rng(Stream::Recovery);
    if (kind == TargetKind::Vehicle && at(w.vehicles, target).status >= VehicleStatus::AwaitingRepair)
        return kNone; // already out of service
    if (kind == TargetKind::Prop) {
        const Edge& road = at(w.edges, target);
        if (road.kind == RoadKind::Water || (!road.points.empty() && road.props.empty())) return kNone;
        if (cell == kNone) { // whatever still stands nearest to a random point
            const double f = r.range(0.2, 0.8);
            double best = 1e9;
            const int slots = cellsOf(kind, target);
            for (int s = 0; s < slots; ++s) {
                double ruined = 0;
                for (const auto& o : w.damages)
                    if (o.kind == kind && o.target == target && o.cell == s && isOpen(o)) ruined = std::max(ruined, o.severity);
                const double along = road.points.empty() ? kPropSlots[s].along : (s + 0.5) / slots;
                const double score = std::abs(along - f) + ruined;
                if (hasProp(road, s) && score < best) best = score, cell = s;
            }
        }
    }
    Damage fresh;
    fresh.id = sizeOf(w.damages);
    fresh.kind = kind;
    fresh.target = target;
    fresh.severity = severity;
    fresh.incident = incident;
    fresh.cause = cause;
    fresh.cell = cell;
    fresh.reached.fill(-1);
    fresh.reached[0] = w.now;
    shatter(fresh, impulse);
    undoWork(fresh);

    // Until the surveyors have been, further damage to the same thing belongs to the same job. Afterwards it is a new one.
    Id id = kNone;
    for (const auto& d : w.damages)
        if (d.kind == kind && d.target == target && d.stage <= RecoveryStage::Recorded &&
            (kind != TargetKind::Prop || d.cell == cell))
            id = d.id;
    const bool known = id != kNone;
    if (known) {
        Damage& d = at(w.damages, id);
        d.severity = physics::combine(d.severity, severity);
        mergeHits(d.hits, fresh.hits);
        if (cause == DamageCause::Fire) d.cause = cause, d.incident = incident;
    } else {
        id = fresh.id;
        w.damages.push_back(std::move(fresh));
    }
    Damage& d = at(w.damages, id);
    const bool closed = d.closesRoad;
    estimate(d);
    if (d.closesRoad && !closed) closeEdge(target);
    applyDamageEffect(d, severity);
    if (!known) schedule(w.now + static_cast<SimTime>(r.range(1, 6) * kHour), EventType::RecoveryStep, id);
    return id;
}

/// `severity` is that of the latest blow; the record may hold more.
void Simulation::applyDamageEffect(Damage& d, double severity) {
    const std::string note =
        "Day " + std::to_string(w.now / kDay) + ": damaged (" + std::to_string(static_cast<int>(severity * 100)) + "%)";
    refreshTarget(d.kind, d.target);
    if (d.kind == TargetKind::Road) {
        Edge& e = at(w.edges, d.target);
        e.condition = std::max(0.02, e.condition * (1 - severity));
    } else if (d.kind == TargetKind::Building) {
        Building& b = at(w.buildings, d.target);
        b.history.push_back(note);
        double torn = 0;
        for (const Hit& h : d.hits) torn = std::max(torn, h.body);
        const Id street = streetInFront(b);
        if (d.cordon == kNone && street != kNone && torn >= kSlight && d.severity > w.scenario.damageModel.cordon) {
            d.cordon = street;
            closeEdge(street);
            log(LogCategory::Recovery, 1,
                at(w.edges, street).name + " is closed in front of " + b.name + " until the debris is cleared.", kNone,
                d.incident);
        }
    } else if (d.kind == TargetKind::Vehicle) {
        Vehicle& v = at(w.vehicles, d.target);
        v.condition = std::max(0.0, v.condition * (1 - severity));
        if (d.replacement)
            v.status = VehicleStatus::WrittenOff;
        else if (!roadworthy(v))
            v.status = VehicleStatus::AwaitingRepair;
        v.history.push_back(note + (d.replacement ? ", written off" : ""));
    }
}

/// New damage to components that a crew has already mended costs the time, money and materials that went into them.
void Simulation::undoWork(const Damage& fresh) {
    for (auto& d : w.damages) {
        if (d.kind != fresh.kind || d.target != fresh.target || !isOpen(d) || d.done <= 0 || d.hits.empty()) continue;
        double lost = 0;
        for (const Hit& h : d.hits)
            for (const Hit& f : fresh.hits)
                if (f.cell == h.cell) lost += std::max(f.body, 0.3 * f.skin);
        lost /= static_cast<double>(d.hits.size());
        if (lost < 0.01) continue;
        d.done *= 1 - std::min(1.0, lost);
        ++d.setbacks;
        if (d.stage == RecoveryStage::Inspection) d.stage = RecoveryStage::Authorised; // finished work needs a crew again
        log(LogCategory::Recovery, 1, "New damage sets back the repair of " + d.label + ".", kNone, fresh.incident);
    }
}

void Simulation::liftCordon(Damage& d) {
    if (d.cordon == kNone) return;
    openEdge(d.cordon);
    log(LogCategory::Recovery, 1, "The debris at " + d.label + " is cleared; " + at(w.edges, d.cordon).name + " reopens.", kNone,
        d.incident);
    d.cordon = kNone;
}

/// A contractor who cannot work takes the crews elsewhere. What is built stays built.
void Simulation::leaveSite(Damage& d) {
    Contractor& k = at(w.contractors, d.contractor);
    k.busy -= d.crews;
    log(LogCategory::Recovery, 1,
        k.name + " leaves " + d.label + " unfinished for lack of " + kStallReasonNames[idx(d.stall)] + ".", kNone, d.incident);
    if (d.kind == TargetKind::Vehicle) at(w.vehicles, d.target).status = VehicleStatus::AwaitingRepair;
    d.crews = 0;
    d.contractor = kNone;
    d.idleDays = 0;
    d.stage = RecoveryStage::Authorised;
    ++d.standDowns;
}

/// Timed stages: discovery, assessment and final inspection. Funding and construction are handled once a day.
/// `visit` tells an inspection that is still due from one that new damage has overtaken.
void Simulation::recoveryStep(Id id, int visit) {
    Damage& d = at(w.damages, id);
    Rng& r = rng(Stream::Recovery);
    if (d.stage == RecoveryStage::Occurred) {
        d.stage = RecoveryStage::Recorded;
        double days =
            d.kind == TargetKind::Vehicle || d.kind == TargetKind::Prop ? r.range(0.3, 1.5) : r.range(1, 4) + 8 * d.severity;
        if (d.kind == TargetKind::Vehicle && at(w.vehicles, d.target).agency != kNone) days *= 0.3; // their own people look at it
        schedule(w.now + static_cast<SimTime>(days * kDay), EventType::RecoveryStep, id);
        if (d.closesRoad || d.severity > 0.4)
            log(LogCategory::Recovery, d.severity > 0.6 ? 2 : 1,
                "Damage recorded: " + d.label + (d.closesRoad ? " is closed." : "."), kNone, d.incident);
    } else if (d.stage == RecoveryStage::Recorded) {
        d.stage = RecoveryStage::Assessed;
        d.cost *= r.range(0.85, 1.3); // the survey replaces the first estimate
    } else if (d.stage == RecoveryStage::Inspection) {
        if (visit != kNone && visit != d.reworks + d.setbacks) return;
        if (d.reworks < 2 && r.chance(0.08)) {
            ++d.reworks;
            d.stage = RecoveryStage::Authorised; // needs a crew again
            d.done = d.labour * 0.85;
            log(LogCategory::Recovery, 1, "Inspection of " + d.label + " finds defects; work resumes.", kNone, d.incident);
            return;
        }
        d.stage = RecoveryStage::Reopened;
        restore(d);
    } else {
        return;
    }
    d.reached[idx(d.stage)] = w.now;
}

void Simulation::restore(Damage& d) {
    const std::string note = "Day " + std::to_string(w.now / kDay) + ": repaired";
    liftCordon(d);
    d.hits.clear();
    d.stall = StallReason::None;
    if (d.kind == TargetKind::Road) {
        // Other open damage to the same road stays: only this job's share is mended.
        Edge& e = at(w.edges, d.target);
        e.condition = std::max(e.condition, 0.95 * openShare(d.kind, d.target));
        if (d.closesRoad) openEdge(d.target);
        refreshTarget(d.kind, d.target);
    } else if (d.kind == TargetKind::Building) {
        Building& b = at(w.buildings, d.target);
        b.sound = d.replacement ? 1.0 : physics::combine(b.sound, d.severity); // the renewed part is as good as new
        refreshTarget(d.kind, d.target);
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

/// Agencies mend what is not badly damaged in workshops of their own, a few vehicles a day and dented ones between two shifts,
/// so that the rest of the fleet stays on the road. Contractors get the wrecks.
void Simulation::workshop(const std::vector<std::pair<double, Id>>& queue) {
    std::vector<int> room;
    for (const Agency& a : w.agencies) room.push_back(2 + sizeOf(a.vehicles) / 10);
    for (const auto& [key, id] : queue) {
        Damage& d = at(w.damages, id);
        if (d.kind != TargetKind::Vehicle || d.replacement || d.stage > RecoveryStage::Authorised || d.contractor != kNone)
            continue;
        Vehicle& v = at(w.vehicles, d.target);
        const bool again = v.status == VehicleStatus::InRepair && d.done > 0; // the inspection was not content
        const bool stands = v.status == VehicleStatus::Available || v.status == VehicleStatus::AwaitingRepair;
        if (v.agency == kNone || isAircraft(v.kind) || d.severity > kOwnWorkshop || !(stands || again) || v.unit != kNone ||
            !atBase(v))
            continue;
        Agency& payer = at(w.agencies, v.agency);
        const double bill = d.cost * (1 - d.done / std::max(1e-9, d.labour));
        if (payer.balance + w.securityEnvelope * payer.budgetShare / 12 < bill || at(room, v.agency) < 1) continue;
        --at(room, v.agency);
        payer.balance -= bill, payer.spentFleet += bill, d.paid += bill;
        v.status = VehicleStatus::InRepair;
        for (RecoveryStage k :
             {RecoveryStage::Authorised, RecoveryStage::Contracted, RecoveryStage::Reconstructing, RecoveryStage::Inspection})
            d.reached[idx(k)] = w.now;
        d.stall = StallReason::None, d.stage = RecoveryStage::Inspection;
        schedule(w.now + static_cast<SimTime>((3 + 30 * d.severity * (1 - d.done / std::max(1e-9, d.labour))) * kHour),
                 EventType::RecoveryStep, id, d.reworks + d.setbacks);
        d.done = d.labour;
    }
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
    workshop(queue);

    const DamageModelDef& model = w.scenario.damageModel;
    const bool foul = w.weather == Weather::Storm || w.weather == Weather::Snow;
    for (const auto& [key, id] : queue) {
        Damage& d = at(w.damages, id);
        const bool vehicle = d.kind == TargetKind::Vehicle;
        if (d.stage == RecoveryStage::Inspection) continue; // the workshop has just had it
        if (vehicle && d.stage <= RecoveryStage::Authorised && roadworthy(at(w.vehicles, d.target))) continue; // it will
        // Owners and their insurers pay for vehicles that belong to no agency.
        Agency* payer =
            vehicle && at(w.vehicles, d.target).agency != kNone ? &at(w.agencies, at(w.vehicles, d.target).agency) : nullptr;
        d.stall = StallReason::None;
        if (d.stage == RecoveryStage::Assessed) {
            // Work starts when a first instalment is available. Agencies pay for their own vehicles and may overdraw to keep them
            // running.
            const double instalment = vehicle && d.replacement ? d.cost : d.cost * 0.2;
            if (vehicle) {
                if (payer && payer->balance + w.securityEnvelope * payer->budgetShare / 12 < instalment && d.priority == 0) {
                    d.stall = StallReason::Funds;
                    continue;
                }
            } else if (w.recoveryFunds < instalment) {
                d.stall = StallReason::Funds;
                continue;
            }
            d.stage = RecoveryStage::Authorised;
            d.reached[idx(d.stage)] = w.now;
        } else if (d.stage == RecoveryStage::Authorised) {
            if (vehicle && d.replacement) {
                if (payer) payer->balance -= d.cost, payer->spentFleet += d.cost;
                d.paid = d.cost;
                d.stage = RecoveryStage::Contracted;
                d.reached[idx(d.stage)] = w.now;
                schedule(w.now + (payer ? 45 : 20) * kDay, EventType::VehicleDelivery, payer ? payer->id : kNone,
                         payer ? static_cast<Id>(at(w.vehicles, d.target).kind) : d.target);
                continue;
            }
            if (d.done > 0) { // nobody returns to an unfinished site for a day's work
                const double next = std::min(kRestart, 1 - d.done / d.labour);
                if (!vehicle && w.recoveryFunds < next * d.cost)
                    d.stall = StallReason::Funds;
                else if (w.materials < next * d.materials)
                    d.stall = StallReason::Materials;
                if (d.stall != StallReason::None) continue;
            }
            d.stall = StallReason::Crews;
            for (int c = 0; c < sizeOf(w.contractors); ++c) {
                Contractor& k = at(w.contractors, c);
                const bool able = vehicle ? k.vehicles : d.kind == TargetKind::Building ? k.buildings : k.roads;
                if (!able || k.busy >= k.crews) continue;
                d.crews = std::min(k.crews - k.busy, d.labour > 150 ? 4 : d.labour > 40 ? 2 : 1);
                k.busy += d.crews;
                d.contractor = c;
                d.stall = StallReason::None;
                d.stage = RecoveryStage::Contracted;
                d.reached[idx(d.stage)] = w.now;
                break;
            }
        } else if (d.stage == RecoveryStage::Contracted) {
            if (vehicle && d.replacement) continue;             // waiting for delivery
            if (vehicle && !atBase(at(w.vehicles, d.target))) { // still where it broke down
                strand(d.target);
                continue;
            }
            if (w.materials < std::min(d.materials * 0.1, 40.0)) {
                d.stall = StallReason::Materials;
                continue;
            }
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
            double insured = bill;
            double& purse = payer ? payer->balance : vehicle ? insured : w.recoveryFunds;
            if (tonnes > w.materials || (!vehicle && bill > purse)) { // the site stands idle until supplies or money arrive
                d.stall = tonnes > w.materials ? StallReason::Materials : StallReason::Funds;
                if (++d.idleDays >= model.standDownDays) leaveSite(d);
                continue;
            }
            d.idleDays = 0;
            w.materials -= tonnes;
            purse -= bill;
            d.paid += bill;
            d.done += work;
            if (payer)
                payer->spentFleet += bill;
            else if (!vehicle)
                w.recoverySpent += bill;
            if (d.done >= d.labour * model.clearanceShare) liftCordon(d);
            if (d.done < d.labour - 1e-9) continue;
            k.busy -= d.crews;
            d.crews = 0;
            ++k.completed;
            d.stage = RecoveryStage::Inspection;
            d.reached[idx(d.stage)] = w.now;
            schedule(w.now + static_cast<SimTime>((vehicle || d.kind == TargetKind::Prop ? 0.2 : r.range(1, 5)) * kDay),
                     EventType::RecoveryStep, id, d.reworks + d.setbacks);
        }
    }
}

} // namespace metro
