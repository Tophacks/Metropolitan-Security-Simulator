// SPDX-License-Identifier: Apache-2.0
// Incidents: emergence from conditions, incomplete first reports, multi-agency dispatch, escalation and closure.
#include "Institutions/Fleet.h"
#include "Physics/DamageModel.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr SimTime kUpdate = 5 * kMinute;
constexpr SimTime kMakeDo = 90 * kMinute; ///< after this long, crews close a scene without a speciality nobody can supply
constexpr SimTime kGiveUp = 10 * kHour;   ///< an incident nobody attends ends by itself
bool contains(const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); }
Capability capabilityOf(const NeedDef& n) { return static_cast<Capability>(indexOfName(kCapabilityNames, n.capability)); }
} // namespace

Id Simulation::typeIndex(const std::string& key) const {
    for (size_t i = 0; i < w.scenario.incidentTypes.size(); ++i)
        if (w.scenario.incidentTypes[i].key == key) return static_cast<Id>(i);
    return kNone;
}

double Simulation::hazard(const IncidentTypeDef& t, const District& d) const {
    if (t.administrative || (!t.districtKinds.empty() && !contains(t.districtKinds, kDistrictKindNames[idx(d.kind)]))) return 0;
    const SimTime hour = w.now % kDay / kHour;
    double load = 0, wear = 0, prevention = 0, patrol = 0;
    for (Id e : d.edges) {
        load += std::min(1.0, at(w.edges, e).load / at(w.edges, e).capacity);
        wear += 1 - at(w.edges, e).condition;
    }
    const double roads = std::max<double>(1, static_cast<double>(d.edges.size()));
    int police = 0;
    for (const auto& ag : w.agencies)
        if (ag.can[idx(Capability::Patrol)])
            prevention += effectOf(ag, Policy::Prevention), patrol += effectOf(ag, Policy::VisiblePatrol), ++police;
    if (police) prevention /= police, patrol /= police;

    const HazardWeights& z = t.hazard;
    double f = 1 + z.traffic * std::min(1.0, 8 * load / roads);
    f *= 1 + z.night * (hour >= 21 || hour < 5 ? 1.0 : 0.0);
    f *= 1 + z.distrust * std::max(0.0, 1 - d.confidence - 0.35) / 0.65;
    f *= 1 + z.wear * wear / roads;
    f *= 1 + z.storm * (w.weather == Weather::Storm  ? 1.0
                        : w.weather == Weather::Snow ? 0.6
                        : w.weather == Weather::Rain ? 0.2
                                                     : 0.0);
    f *= 1 + z.heat * (w.weather == Weather::Heat ? 1.0 : 0.0);
    f *= 1 - z.preventionRelief * prevention;
    f *= 1 - z.patrolRelief * patrol;
    return std::max(0.0, t.ratePerDay * w.scenario.tuning.incidentRate * d.representedResidents / 100000.0 * f);
}

void Simulation::incidentsHour() {
    Rng& r = rng(Stream::Events);
    for (Id d = 0; d < sizeOf(w.districts); ++d)
        for (Id t = 0; t < sizeOf(w.scenario.incidentTypes); ++t) {
            const IncidentTypeDef& k = at(w.scenario.incidentTypes, t);
            const double rate = hazard(k, at(w.districts, d)) / 24;
            const double u = r.uniform(), v = r.uniform(); // drawn even when the rate is zero, so streams stay aligned
            if (rate <= 0 || u >= 1 - std::exp(-rate)) continue;
            createIncident(t, d, lerp(k.severityMin, k.severityMax, v * v)); // small incidents are more common than large ones
        }
}

Id Simulation::createIncident(Id type, Id district, double severity, Id parent, Id edge, Id building) {
    Rng& r = rng(Stream::Events);
    const IncidentTypeDef& t = at(w.scenario.incidentTypes, type);
    const District& d = at(w.districts, district);
    Incident inc;
    inc.id = sizeOf(w.incidents);
    inc.type = inc.reportedType = type;
    inc.severity = clamp01(severity);
    inc.district = district;
    inc.parent = parent;
    inc.created = w.now;
    ++w.today.incidents;

    if (t.administrative) {
        inc.status = IncidentStatus::Administrative;
        inc.reported = w.now;
        inc.certainty = 0.4;
        inc.node = d.roadNodes[0];
        w.incidents.push_back(inc);
        return inc.id;
    }

    const bool afloat = !t.needs.empty() && t.needs[0].capability == "marine" && !d.waterNodes.empty();
    if (afloat) {
        inc.node = at(d.waterNodes, r.index(sizeOf(d.waterNodes)));
    } else if (t.damageTarget == "building" && !d.buildings.empty()) {
        inc.building = building != kNone ? building : at(d.buildings, r.index(sizeOf(d.buildings)));
        inc.node = at(w.buildings, inc.building).node;
        inc.edge = at(w.nodes, inc.node).edges[0];
    } else {
        inc.edge = edge;
        if (inc.edge == kNone) {
            // Collisions happen where the traffic is; other incidents anywhere on the street network.
            double total = 0;
            for (Id e : d.edges) total += t.hazard.traffic > 0 ? at(w.edges, e).volumeTrend + 0.2 : 1;
            double u = r.uniform() * total;
            inc.edge = d.edges.back();
            for (Id e : d.edges)
                if ((u -= t.hazard.traffic > 0 ? at(w.edges, e).volumeTrend + 0.2 : 1) < 0) {
                    inc.edge = e;
                    break;
                }
        }
        inc.node = at(w.edges, inc.edge).from;
        if (at(w.nodes, inc.node).district != district && at(w.nodes, at(w.edges, inc.edge).to).district == district)
            inc.node = at(w.edges, inc.edge).to;
    }
    for (const auto& n : t.needs)
        inc.work.push_back(unitsNeeded(n, inc.severity) * (t.sceneMinutes + t.sceneMinutesSevere * inc.severity));

    // First reports are incomplete: the severity is an estimate and the kind may be mistaken.
    inc.reportedSeverity = clamp01(r.normal(inc.severity, t.reportNoise));
    inc.certainty = clamp01(1 - 2 * t.reportNoise);
    if (r.chance(t.mistakenChance)) inc.reportedType = typeIndex(t.mistakenFor), inc.certainty *= 0.6;
    inc.reported = w.now + std::max<SimTime>(30, static_cast<SimTime>(r.exponential(t.detectMinutes * 60)));

    reactToIncident(inc);
    if (t.blocksRoad && inc.edge != kNone && inc.severity > 0.25) {
        inc.blocking = true;
        closeEdge(inc.edge);
    }
    w.incidents.push_back(std::move(inc));
    Incident& stored = w.incidents.back();
    w.activeIncidents.push_back(stored.id);
    if (r.chance(t.damageChance * (0.4 + stored.severity))) incidentDamage(stored);
    if (t.casualtyChance > 0) {
        int hurt = 0;
        for (int i = 0; i < 1 + static_cast<int>(stored.severity * 4); ++i)
            hurt += r.chance(t.casualtyChance * (0.3 + stored.severity));
        if (hurt) injureCivilians(stored, hurt);
    }
    schedule(stored.reported, EventType::IncidentReport, stored.id);
    return stored.id;
}

void Simulation::incidentDamage(Incident& inc) {
    Rng& r = rng(Stream::Events);
    const IncidentTypeDef& t = def(inc);
    const double sev = inc.severity * r.range(0.4, 1.0);
    const auto cause = static_cast<DamageCause>(indexOfName(kDamageCauseNames, t.damageCause));
    if (t.damageTarget == "building" && inc.building != kNone) {
        addDamage(TargetKind::Building, inc.building, sev, inc.id, cause);
    } else if (inc.edge != kNone) {
        if (t.hazard.traffic > 0) { // a collision breaks street furniture rather than the road itself
            const double speed = at(w.edges, inc.edge).speed * r.range(0.3, 1.1);
            const physics::MaterialDef& furniture = w.scenario.damageModel.materials.of[idx(physics::Material::Furniture)];
            addDamage(TargetKind::Prop, inc.edge, physics::severity(furniture.toughness, speed) * r.range(0.4, 1.0), inc.id);
            if (inc.severity > 0.75) addDamage(TargetKind::Road, inc.edge, sev * 0.4, inc.id, cause);
        } else {
            addDamage(TargetKind::Road, inc.edge, sev, inc.id, cause);
        }
    }
}

int Simulation::unitsNeeded(const NeedDef& n, double severity) const {
    return std::max(0, static_cast<int>(std::ceil(n.base + n.perSeverity * severity - 0.25)));
}

std::vector<Simulation::Claim> Simulation::jurisdictionFor(const Incident& inc) const {
    const std::string& type = at(w.scenario.incidentTypes, inc.reportedType).key;
    const std::string district = kDistrictKindNames[idx(at(w.districts, inc.district).kind)];
    const std::string road = inc.edge != kNone ? kRoadKindNames[idx(at(w.edges, inc.edge).kind)] : "";
    std::vector<Claim> claims;
    for (const auto& ag : w.agencies) {
        Claim best{ag.id, -1, false};
        for (const auto& j : ag.jurisdiction) {
            if (!j.incidents.empty() && !contains(j.incidents, type)) continue;
            if (!j.districtKinds.empty() && !contains(j.districtKinds, district)) continue;
            if (!j.roadKinds.empty() && !contains(j.roadKinds, road)) continue;
            // A narrower mandate outranks a general one.
            const double score = (j.primary ? 10 : 0) + (j.incidents.empty() ? 0 : 1) + (j.districtKinds.empty() ? 0 : 2) +
                                 (j.roadKinds.empty() ? 0 : 2);
            if (score > best.score) best.score = score, best.primary = j.primary;
        }
        if (best.score >= 0) claims.push_back(best);
    }
    std::stable_sort(claims.begin(), claims.end(), [](const Claim& a, const Claim& b) { return a.score > b.score; });
    return claims;
}

void Simulation::incidentReport(Id id) {
    {
        Incident& inc = at(w.incidents, id);
        if (inc.status != IncidentStatus::Undetected) return;
        inc.status = IncidentStatus::Reported;
        inc.reported = w.now;
        const auto claims = jurisdictionFor(inc);
        inc.lead = claims.empty() ? 0 : claims[0].agency;
        const IncidentTypeDef& shown = at(w.scenario.incidentTypes, inc.reportedType);
        log(LogCategory::Incident,
            inc.severity > 0.6   ? 2
            : inc.severity > 0.3 ? 1
                                 : 0,
            shown.label + " reported in " + at(w.districts, inc.district).name +
                (inc.building != kNone ? " at " + at(w.buildings, inc.building).name
                 : inc.edge != kNone   ? " on " + at(w.edges, inc.edge).name
                                       : "") +
                ".",
            inc.lead, id);

        // Two primary mandates of equal weight are contested. Cooperation and trust between the agencies decide how that ends.
        if (inc.severity > 0.3 && claims.size() > 1 && claims[1].primary && claims[0].score - claims[1].score < 0.5) {
            Rng& r = rng(Stream::Dispatch);
            const Id a = claims[0].agency, b = claims[1].agency;
            const double cooperation = at(at(w.agencies, a).cooperation, b);
            Protocol* agreed = nullptr;
            for (auto& p : w.protocols)
                if (p.type == inc.reportedType && p.until > w.now &&
                    ((p.lead == a && p.other == b) || (p.lead == b && p.other == a)))
                    agreed = &p;
            bool allied = false; // agencies working a joint operation rarely quarrel
            for (const auto& j : w.jointOperations) allied |= !j.complete && ((j.a == a && j.b == b) || (j.a == b && j.b == a));
            const bool coin = r.chance(0.5), quarrel = r.chance((allied ? 0.1 : 0.35) * (1 - cooperation));
            inc.lead = agreed ? agreed->lead : coin ? a : b;
            if (agreed) ++agreed->used;
            if (!agreed && quarrel) {
                inc.disputed = true;
                for (Id x : {a, b}) ++at(w.agencies, x).stats.disputes;
                at(at(w.agencies, a).cooperation, b) = at(at(w.agencies, b).cooperation, a) = clamp01(cooperation - 0.02);
                const Id kind = typeIndex("interagency_dispute");
                log(LogCategory::Agency, 1,
                    at(w.agencies, a).shortName + " and " + at(w.agencies, b).shortName + " both claim the " + shown.label +
                        " in " + at(w.districts, inc.district).name + ".",
                    a, id);
                if (kind != kNone) {
                    const Id dispute = createIncident(kind, inc.district, inc.severity, id); // may move `inc`
                    at(w.incidents, dispute).lead = a;
                    at(w.incidents, dispute).subject = b;
                    openInvestigation(at(w.incidents, dispute));
                }
            }
        }
    }
    Incident& inc = at(w.incidents, id);
    ++at(w.agencies, inc.lead).stats.handled;
    // A dispute costs time before anybody is sent.
    if (!inc.disputed) dispatch(inc);
    schedule(w.now + kUpdate, EventType::IncidentUpdate, id);
}

void Simulation::dispatch(Incident& inc) {
    const IncidentTypeDef& t = def(inc);
    const IncidentTypeDef& believed = at(w.scenario.incidentTypes, inc.certainty > 0.8 ? inc.type : inc.reportedType);
    const Agency& lead = at(w.agencies, inc.lead);
    const auto claims = jurisdictionFor(inc);
    // Dispatchers act on what they believe. The true needs only show once a crew is on scene.
    const auto& needs = inc.arrived ? t.needs : believed.needs;
    for (size_t i = 0; i < needs.size(); ++i) {
        const NeedDef& n = needs[i];
        if (inc.arrived && inc.work[i] <= 0) continue;
        const Capability cap = capabilityOf(n);
        const double caution = 0.15 * (effectOf(lead, Policy::Preparedness) - 0.5);
        int missing = unitsNeeded(n, clamp01((inc.arrived ? inc.severity : inc.reportedSeverity) + caution));
        if (const Scene* s = i == 0 ? sceneOf(inc.id) : nullptr) missing += s->requests; // asked for by the crew on scene
        for (Id u : inc.units)
            if (provides(at(w.vehicles, at(w.units, u).vehicle).kind, cap) && at(w.agencies, at(w.units, u).agency).can[idx(cap)])
                --missing;
        while (missing-- > 0) {
            Id best = kNone;
            double bestScore = -1e18;
            for (const auto& u : w.units) {
                if (u.incident != kNone ||
                    (u.status != UnitStatus::Station && u.status != UnitStatus::Patrolling && u.status != UnitStatus::Returning))
                    continue;
                const Agency& ag = at(w.agencies, u.agency);
                if (!ag.can[idx(cap)] || !provides(at(w.vehicles, u.vehicle).kind, cap)) continue;
                double penalty = 0;
                if (ag.id != lead.id) {
                    bool claimant = false;
                    for (const auto& c : claims) claimant |= c.agency == ag.id;
                    const double cooperation = at(lead.cooperation, ag.id);
                    if (!claimant && cooperation * (0.5 + effectOf(ag, Policy::MutualAid)) < 0.3)
                        continue; // no agreement strong enough
                    penalty = claimant ? 2 : 10 - 6 * cooperation;
                }
                const Id here = u.mover != kNone ? at(w.movers, u.mover).node : u.node;
                const double metres = std::abs(at(w.nodes, here).x - at(w.nodes, inc.node).x) +
                                      std::abs(at(w.nodes, here).y - at(w.nodes, inc.node).y);
                double skill = 0, fatigue = 0;
                for (Id p : u.crew) skill += at(w.people, p).skill, fatigue += at(w.people, p).fatigue;
                const double crew = std::max<double>(1, static_cast<double>(u.crew.size()));
                // Interrupting a crew has a price, but never so high that a distant free crew is sent to something nearby.
                const double interruption = u.duty == Duty::Break      ? 1.5
                                            : u.duty == Duty::Briefing ? 1.0
                                            : u.duty == Duty::Standby  ? 0
                                                                       : 0.4;
                const double score =
                    -metres / 1000 - penalty - interruption + 2 * skill / crew - 1.5 * fatigue / crew; // roughly minutes
                if (score > bestScore) bestScore = score, best = u.id;
            }
            if (best == kNone) break;
            Unit& u = at(w.units, best);
            u.incident = inc.id;
            if (u.duty == Duty::Briefing) u.briefing *= 0.6; // they leave before the end of it
            setDuty(u, Duty::Response);
            inc.units.push_back(best);
            if (u.agency != lead.id && !std::count(inc.assisting.begin(), inc.assisting.end(), u.agency)) {
                inc.assisting.push_back(u.agency);
                ++at(w.agencies, u.agency).stats.mutualAid;
            }
            sendUnit(best, inc.node, UnitStatus::Responding);
        }
    }
}

void Simulation::incidentUpdate(Id id) {
    if (at(w.incidents, id).status != IncidentStatus::Reported && at(w.incidents, id).status != IncidentStatus::OnScene) return;
    Rng& r = rng(Stream::Events);
    {
        Incident& inc = at(w.incidents, id);
        const IncidentTypeDef& t = def(inc);
        bool unserved = false, finished = true, present = false, improvised = false;
        const double pace = minds() ? sceneUpdate(inc) : 1;
        for (size_t i = 0; i < t.needs.size(); ++i) {
            const Capability cap = capabilityOf(t.needs[i]);
            double power = 0;
            for (Id uid : inc.units) {
                const Unit& u = at(w.units, uid);
                if (u.status != UnitStatus::OnScene) continue;
                present = true;
                const Agency& ag = at(w.agencies, u.agency);
                if (!provides(at(w.vehicles, u.vehicle).kind, cap) || !ag.can[idx(cap)]) continue;
                double skill = 0;
                for (Id p : u.crew) skill += at(w.people, p).skill * (1 - 0.4 * at(w.people, p).fatigue);
                const Official* o = chief(ag);
                const double support =
                    1 + 0.15 * (u.briefing - 0.6) + 0.15 * (u.kit - 0.6) + 0.4 * (commandOf(ag, Branch::Patrol) - 0.6);
                power += (0.5 + skill / std::max<double>(1, static_cast<double>(u.crew.size()))) *
                         (0.85 + 0.3 * (o ? o->crisis : 0.3)) * support;
            }
            if (inc.work[i] > 0 && power == 0) {
                unserved = true;
                if (inc.work[0] <= 0 && i > 0 && w.now - inc.reported > kMakeDo) {
                    inc.work[i] = 0;
                    improvised = true;
                }
            }
            inc.work[i] -= pace * power * static_cast<double>(kUpdate) / 60;
            finished &= inc.work[i] <= 0;
        }
        if (present && inc.certainty < 1) { // the first crew corrects the picture
            if (inc.reportedType != inc.type)
                log(LogCategory::Incident, 1,
                    "Crews on scene in " + at(w.districts, inc.district).name + " confirm a " + t.label + ", not a " +
                        at(w.scenario.incidentTypes, inc.reportedType).label + ".",
                    inc.lead, id);
            inc.reportedType = inc.type;
            inc.reportedSeverity = inc.severity;
            inc.certainty = 1;
        }
        if (finished) {
            closeIncident(inc, IncidentStatus::Resolved,
                          t.lawful     ? "concluded peacefully"
                          : improvised ? "resolved without every speciality it needed"
                                       : "resolved");
            return;
        }
        // Crews whose part is done become available again while others keep working.
        for (size_t k = inc.units.size(); k-- > 0;) {
            const Id uid = inc.units[k];
            const Unit& u = at(w.units, uid);
            if (u.status != UnitStatus::OnScene) continue;
            bool needed = false;
            for (size_t i = 0; i < t.needs.size(); ++i)
                needed |= inc.work[i] > 0 && provides(at(w.vehicles, u.vehicle).kind, capabilityOf(t.needs[i])) &&
                          at(w.agencies, u.agency).can[idx(capabilityOf(t.needs[i]))];
            if (needed || inc.units.size() == 1) continue;
            inc.units.erase(inc.units.begin() + static_cast<std::ptrdiff_t>(k));
            releaseUnit(uid);
        }
        if (unserved && !t.lawful)
            inc.severity =
                clamp01(inc.severity + t.escalationPerHour * static_cast<double>(kUpdate) / static_cast<double>(kHour));
        if (w.now - inc.reported > kGiveUp) {
            closeIncident(inc, IncidentStatus::Expired, "ended without an adequate response");
            return;
        }
        // Crews can be hurt when an incident is violent; restraint and preparation lower the risk.
        const Scene* scene = sceneOf(id);
        const double peril = !scene                              ? 1
                             : scene->approach == Approach::Hold ? 0.3
                                                                 : 0.4 + 1.1 * scene->tension; // a calmer scene is a safer one
        if (present && !t.lawful && t.hazard.distrust > 0 && inc.severity > 0.4 && r.chance(0.004 * inc.severity * peril)) {
            const Unit& u = at(w.units, inc.units[0]);
            if (!u.crew.empty()) {
                Person& p = at(w.people, u.crew[0]);
                if (p.status == PersonStatus::Active) {
                    p.status = PersonStatus::Injured;
                    p.statusUntil = w.now + static_cast<SimTime>(r.range(3, 45) * kDay);
                    schedule(p.statusUntil, EventType::PersonRecovered, p.id);
                    log(LogCategory::Agency, 1, p.name + " of the " + at(w.agencies, u.agency).shortName + " is injured on duty.",
                        u.agency, id);
                    if (minds()) {
                        mind(p.id).health = clamp01(mind(p.id).health - r.range(0.1, 0.4));
                        remember(p.id, MemoryKind::Injury, -0.8, 0.9, kNone, inc.district, static_cast<int>(situationOf(inc)));
                    }
                }
            }
        }
        dispatch(inc);
        schedule(w.now + kUpdate, EventType::IncidentUpdate, id);
    }

    // Escalation creates a separate incident, so a lawful assembly is never relabelled as the disorder that follows it.
    Incident& inc = at(w.incidents, id);
    const IncidentTypeDef& t = def(inc);
    if (t.escalatesTo.empty()) return;
    const Agency& lead = at(w.agencies, inc.lead);
    double p = t.escalatesChance * static_cast<double>(kUpdate) / static_cast<double>(kHour) * (0.3 + inc.severity);
    p *= t.lawful ? 1.6 - 1.2 * effectOf(lead, Policy::ForceRestraint) - 0.4 * at(w.districts, inc.district).confidence : 1.0;
    if (const Scene* s = sceneOf(id)) p *= 0.3 + 1.6 * s->tension; // how the officers handle it matters
    if (!r.chance(std::max(0.0, p))) return;
    const Id type = typeIndex(t.escalatesTo);
    for (Id a : w.activeIncidents)
        if (at(w.incidents, a).parent == id && at(w.incidents, a).type == type) return;
    if (Scene* s = sceneOf(id)) s->escalated = true;
    const Id edge = inc.edge, building = inc.building, district = inc.district;
    const double severity = clamp01(0.25 + 0.6 * inc.severity * r.uniform());
    log(LogCategory::Incident, 2,
        at(w.scenario.incidentTypes, type).label + " develops near the " + t.label + " in " + at(w.districts, district).name +
            ".",
        inc.lead, id);
    createIncident(type, district, severity, id, edge, building);
}

void Simulation::closeIncident(Incident& inc, IncidentStatus status, const std::string& outcome) {
    const IncidentTypeDef& t = def(inc);
    inc.status = status;
    inc.outcome = outcome;
    inc.closed = w.now;
    w.activeIncidents.erase(std::remove(w.activeIncidents.begin(), w.activeIncidents.end(), inc.id), w.activeIncidents.end());
    if (inc.blocking) openEdge(inc.edge), inc.blocking = false;

    Rng& r = rng(Stream::Events);
    District& d = at(w.districts, inc.district);
    Agency& lead = at(w.agencies, inc.lead);
    const bool good = status == IncidentStatus::Resolved;
    for (AgencyStats* s : {&lead.stats, &lead.monthStats}) ++(good ? s->resolved : s->expired);
    w.today.resolved += good;

    // People judge both the event and how it was handled.
    const double minutes = inc.arrived ? static_cast<double>(inc.arrived - inc.reported) / 60 : 60;
    double change = -t.confidenceCost * inc.severity * (good ? 0.22 : 1.0);
    if (good) change += 0.0005 * (1 - clamp01(minutes / 25));
    if (t.lawful) change += good ? 0.004 * (effectOf(lead, Policy::ForceRestraint) - 0.35) : -0.004;
    d.confidence = sway(d.confidence, change);
    lead.reputation = sway(lead.reputation, 0.4 * change);

    if (minds()) sceneClosed(inc, good);

    // Vehicles at the scene of a serious violent incident or fire may be damaged.
    std::vector<Id> units;
    units.swap(inc.units);
    const Id id = inc.id;
    const bool rough = !t.lawful && inc.severity > 0.35 && t.confidenceCost > 0;
    for (Id u : units) {
        const int reports = inc.severity > 0.4 ? 2 : 1;
        at(w.units, u).reports += reports;
        at(w.agencies, at(w.units, u).agency).ops.reportsDue += reports;
        for (Id p : at(w.units, u).crew) {
            Person& q = at(w.people, p);
            ++q.handled;
            q.skill = clamp01(q.skill + 0.0006 * (1 - q.skill));
            q.fatigue = std::min(1.0, q.fatigue + 0.02);
            if (good && inc.severity > 0.6 && r.chance(0.05)) {
                ++q.commendations;
                if (minds()) remember(p, MemoryKind::Commended, 0.6, 0.7, kNone, inc.district);
            }
        }
        if (rough && r.chance(0.05 * inc.severity))
            addDamage(TargetKind::Vehicle, at(w.units, u).vehicle, r.range(0.15, 1.0) * inc.severity, id);
    }
    log(LogCategory::Incident, good ? 0 : 1,
        t.label + " in " + d.name + " " + outcome + (inc.casualties ? " (" + std::to_string(inc.casualties) + " injured)" : "") +
            ".",
        inc.lead, id);
    if (r.chance(t.investigationChance * (0.4 + inc.severity))) openInvestigation(inc);
    if (Official* o = chief(lead); o && inc.severity > 0.6)
        remember(*o, good ? "crisis_resolved" : "crisis_lost", good ? 0.35 : -0.6, inc.severity);
    for (Id u : units) releaseUnit(u);
}

} // namespace metro
