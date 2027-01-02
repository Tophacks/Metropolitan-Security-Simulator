// SPDX-License-Identifier: Apache-2.0
// Incidents: emergence from conditions, incomplete first reports, multi-agency dispatch, escalation and closure.
#include "Establishment/Establishment.h"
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

/// What the profile of the game makes more frequent. Assemblies, disorder that grows from them and everything else stay as they
/// are.
bool Simulation::confrontation(const IncidentTypeDef& t) const {
    return w.society.enabled && (t.key == "violent_crime" || t.key == "armed_incident" || t.key == "security_threat");
}

void Simulation::incidentsHour() {
    Rng& r = rng(Stream::Events);
    for (Id d = 0; d < sizeOf(w.districts); ++d)
        for (Id t = 0; t < sizeOf(w.scenario.incidentTypes); ++t) {
            const IncidentTypeDef& k = at(w.scenario.incidentTypes, t);
            const double rate =
                hazard(k, at(w.districts, d)) / 24 * (confrontation(k) ? w.scenario.tuning.frequency().encounters : 1);
            const double u = r.uniform(), v = r.uniform(); // drawn even when the rate is zero, so streams stay aligned
            if (rate <= 0 || u >= 1 - std::exp(-rate)) continue;
            const double severity = lerp(k.severityMin, k.severityMax, v * v); // small incidents are more common than large ones
            if (!w.society.enabled) {
                createIncident(t, d, severity);
                continue;
            }
            // As many as the rate says, at any time of the hour. One draw decides the number: a Poisson distribution, inverted.
            double term = std::exp(-rate), below = term;
            int count = 0;
            for (; 1 - u > below && count < 60; below += term) term *= rate / ++count;
            for (; count > 0; --count) schedule(w.now + w.society.rng.between(0, kHour - 1), EventType::Arises, t, d);
        }
}

/// In a world with characters: conditions tempt, a person decides.
void Simulation::arises(Id type, Id district) {
    const IncidentTypeDef& k = at(w.scenario.incidentTypes, type);
    const double v = w.society.rng.uniform(), severity = lerp(k.severityMin, k.severityMax, v * v);
    if (personal(k))
        temptationHour(k, district, severity);
    else if (k.lawful)
        planAssembly(district, grievance(district));
    else if (k.key != "civil_disturbance") // which only people can cause
        createIncident(type, district, severity);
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
        if (inc.edge == kNone && w.regional.enabled && t.key == "traffic_collision") {
            std::vector<Id> occupied;
            for (const auto& m : w.movers)
                if (m.active && m.kind == MoverKind::Civilian && m.mode == TravelMode::Drive && m.on != kNone &&
                    m.vehicle != kNone && at(w.edges, m.on).district == district &&
                    at(w.vehicles, m.vehicle).status == VehicleStatus::Available)
                    occupied.push_back(m.on);
            std::vector<Id> shared; // it takes two, as a rule
            for (Id e : occupied) {
                std::vector<Point2> cars;
                for (const auto& m : w.movers)
                    if (m.active && m.on == e && m.vehicle != kNone && m.kind != MoverKind::Unit && m.mode == TravelMode::Drive) {
                        double x, y, h;
                        moverPosition(m, x, y, h);
                        cars.push_back({x, y});
                    }
                bool near = false; // close enough to meet
                for (size_t a = 0; a < cars.size(); ++a)
                    for (size_t b = 0; b < a; ++b) near |= std::hypot(cars[a].x - cars[b].x, cars[a].y - cars[b].y) < 120;
                if (near) shared.push_back(e);
            }
            if (!shared.empty()) occupied = std::move(shared);
            if (!occupied.empty()) inc.edge = at(occupied, w.regional.rng.index(sizeOf(occupied)));
        }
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
    if (call_.active) {
        inc.node = call_.place.id;
        if (inc.building == kNone) inc.building = building;
        if (inc.edge == kNone && !at(w.nodes, inc.node).edges.empty()) inc.edge = at(w.nodes, inc.node).edges[0];
        if (call_.agency != kNone) inc.lead = call_.agency;
        w.society.spots.push_back({inc.id, call_.place});
    }
    for (const auto& n : t.needs)
        inc.work.push_back(unitsNeeded(n, inc.severity) * (t.sceneMinutes + t.sceneMinutesSevere * inc.severity));

    // First reports are incomplete: the severity is an estimate and the kind may be mistaken.
    inc.reportedSeverity = clamp01(r.normal(inc.severity, t.reportNoise));
    inc.certainty = clamp01(1 - 2 * t.reportNoise);
    if (r.chance(t.mistakenChance)) inc.reportedType = typeIndex(t.mistakenFor), inc.certainty *= 0.6;
    inc.reported = w.now + std::max<SimTime>(30, static_cast<SimTime>(r.exponential(t.detectMinutes * 60)));

    if (call_.active) { // somebody has already noticed, or the crews chose the time
        inc.reported = w.now + r.between(20, 60);
        if (call_.clock != kNone) {
            inc.reported = w.now - w.now % kDay + call_.clock;
            while (inc.reported <= w.now + 30 * kMinute) inc.reported += kDay;
        }
    }

    if (!call_.active || call_.clock == kNone) reactToIncident(inc);
    if (t.blocksRoad && !(w.society.enabled && (t.lawful || personal(t) || t.key == "civil_disturbance")) && inc.edge != kNone &&
        inc.severity > 0.25) {
        inc.blocking = true;
        closeEdge(inc.edge);
    }
    w.incidents.push_back(std::move(inc));
    Incident& stored = w.incidents.back();
    const Id made = stored.id;
    const SimTime reported = stored.reported;
    w.activeIncidents.push_back(made);
    // Where residents are characters, what is broken and who is hurt follows from what each of them did.
    const bool individual = w.society.enabled && (personal(t) || t.key == "civil_disturbance");
    if (r.chance(t.damageChance * (0.4 + stored.severity)) && !individual) incidentDamage(stored);
    if (t.casualtyChance > 0 && !individual && !(w.society.enabled && t.key == "medical_emergency") &&
        !(w.regional.enabled && t.key == "traffic_collision")) {
        int hurt = 0;
        for (int i = 0; i < 1 + static_cast<int>(stored.severity * 4); ++i)
            hurt += r.chance(t.casualtyChance * (0.3 + stored.severity));
        if (hurt) injureCivilians(stored, hurt);
    }
    // Somebody hurt may need an ambulance of their own: another incident, which can move `stored`.
    if (w.society.enabled && t.key == "fire" && at(w.incidents, made).building != kNone) fireAlarm(made);
    regionalIncident(at(w.incidents, made)); // may create another one, for somebody hurt in this
    emergencyArises(made);
    schedule(reported, EventType::IncidentReport, made);
    return made;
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

/// How many crews the lead agency thinks right. The definition of the incident only says what such a call usually takes; the rest
/// is the judgement of whoever leads: how careful and how good in a crisis they are, how many crews are free and what else is
/// waiting.
int Simulation::unitsJudged(const Incident& inc, const NeedDef& n, double severity) const {
    const double usual = n.base + n.perSeverity * severity;
    if (usual <= 0) return 0;
    const Capability cap = capabilityOf(n);
    const Agency& lead = at(w.agencies, inc.lead);
    const Official* o = chief(lead);
    const double skill = o ? o->crisis : 0.3, nerves = o ? o->traits[4] + 0.5 * o->stress : 0.7;
    // A misjudgement stays the same for as long as this incident and this leader do. A capable leader makes smaller ones.
    Rng own(w.seed ^ (0x6a09e667f3bcc909ull + static_cast<uint64_t>(inc.id) * 131 + static_cast<uint64_t>(inc.lead)));
    const double error = inc.arrived ? 0 : (own.uniform() - 0.5) * 1.4 * (1 - skill);
    double wanted = usual + 0.8 * (effectOf(lead, Policy::Preparedness) - 0.5) + 0.5 * (nerves - 0.5) + error;

    int free = 0, crews = 0, worse = 0;
    for (const auto& u : w.units) {
        if (u.status == UnitStatus::OffDuty || !at(w.agencies, u.agency).can[idx(cap)] ||
            !provides(at(w.vehicles, u.vehicle).kind, cap))
            continue;
        ++crews;
        free += u.incident == kNone;
    }
    for (Id id : w.activeIncidents) { // calls that seem worse and still have nobody
        const Incident& other = at(w.incidents, id);
        if (id == inc.id || other.status != IncidentStatus::Reported || !other.units.empty()) continue;
        for (const auto& need : at(w.scenario.incidentTypes, other.reportedType).needs)
            worse += capabilityOf(need) == cap && need.base > 0 && other.reportedSeverity > severity;
    }
    const double cover = static_cast<double>(free - worse) / std::max(1, crews);
    if (cover < 0.4) wanted -= (0.4 - cover) * 3 * (1.1 - severity); // the rest of the city needs somebody too
    // One crew always goes when the call needs this service, unless a worse call would lose the last one to something small.
    const bool waits = free <= worse && severity < 0.35 && cap != Capability::Medical && w.now - inc.reported < 40 * kMinute;
    const int least = n.base > 0 && !waits ? 1 : 0;
    return std::clamp(static_cast<int>(std::lround(wanted)), least, static_cast<int>(std::ceil(usual)) + 2);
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
            // A service may claim a matter for itself only where the law lets it lead.
            const bool primary = j.primary && (!w.law.enabled || section("leads", type, &ag));
            // A narrower mandate outranks a general one.
            const double score = (primary ? 10 : 0) + (j.incidents.empty() ? 0 : 1) + (j.districtKinds.empty() ? 0 : 2) +
                                 (j.roadKinds.empty() ? 0 : 2);
            if (score > best.score) best.score = score, best.primary = primary;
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
        const bool planned = w.society.enabled && inc.lead != kNone &&
                             (at(w.scenario.incidentTypes, inc.type).key == "arrest_operation" || caseOf(id) != kNone);
        if (!planned) inc.lead = claims.empty() ? 0 : claims[0].agency;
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
        if (!planned && inc.severity > 0.3 && claims.size() > 1 && claims[1].primary && claims[0].score - claims[1].score < 0.5) {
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
    if (w.society.enabled) callerWaits(at(w.incidents, id)), searchBegins(id);
    Incident& inc = at(w.incidents, id);
    regionalReport(inc, inc.lead, false);
    ++at(w.agencies, inc.lead).stats.handled;
    // A dispute costs time before anybody is sent.
    if (!inc.disputed) dispatch(inc);
    schedule(w.now + kUpdate, EventType::IncidentUpdate, id);
}

void Simulation::commit(Incident& inc, Id unit) {
    Unit& u = at(w.units, unit);
    u.incident = inc.id;
    if (u.duty == Duty::Briefing) u.briefing *= 0.6; // they leave before the end of it
    setDuty(u, Duty::Response);
    inc.units.push_back(unit);
    if (u.agency != inc.lead && !std::count(inc.assisting.begin(), inc.assisting.end(), u.agency)) {
        inc.assisting.push_back(u.agency);
        ++at(w.agencies, u.agency).stats.mutualAid;
    }
    sendUnit(unit, inc.node, UnitStatus::Responding);
}

void Simulation::dispatch(Incident& inc) {
    const IncidentTypeDef& t = def(inc);
    const IncidentTypeDef& believed = at(w.scenario.incidentTypes, inc.certainty > 0.8 ? inc.type : inc.reportedType);
    const Agency& lead = at(w.agencies, inc.lead);
    const auto claims = jurisdictionFor(inc);
    if (!inc.arrived && inc.units.empty() && w.now - inc.reported < 7 * kMinute && disrupted(inc.lead)) return;
    // Dispatchers act on what they believe. The true needs only show once a crew is on scene.
    auto needs = inc.arrived ? t.needs : believed.needs;
    const bool team = w.law.enabled && teamWanted(inc.id); // a crew has asked for specialists
    if (!inc.arrived && believed.key == "armed_incident" && inc.reportedSeverity > 0.45 && !engagementAt(inc.id))
        for (Specialism with : {Specialism::Negotiation, Specialism::Medical}) askSupport(with, inc.id, kNone, kNone);
    // Where a commander expects danger, those who can talk and those who can look set out together with the crews.
    if (const Operation* plan = w.law.enabled && !inc.arrived ? operationAt(inc.id) : nullptr; plan && plan->specialists > 0)
        for (Specialism with : {Specialism::Negotiation, Specialism::Technical}) askSupport(with, inc.id, kNone, kNone);
    const size_t usual = needs.size();
    if (team) needs.push_back({kCapabilityNames[idx(Capability::Tactical)], 1, 0});
    for (Capability c : sceneWants(inc.id)) {
        const auto same = std::find_if(needs.begin() + static_cast<std::ptrdiff_t>(usual), needs.end(),
                                       [&](const NeedDef& n) { return n.capability == kCapabilityNames[idx(c)]; });
        if (same == needs.end())
            needs.push_back({kCapabilityNames[idx(c)], 1, 0});
        else
            same->base += 1;
    }
    for (size_t i = 0; i < needs.size(); ++i) {
        const NeedDef& n = needs[i];
        const bool asked = i >= usual;
        if (!asked && inc.arrived && inc.work[i] <= 0) continue;
        const Capability cap = capabilityOf(n);
        const double caution = 0.15 * (effectOf(lead, Policy::Preparedness) - 0.5);
        const double seems = inc.arrived ? inc.severity : inc.reportedSeverity;
        int missing = w.society.enabled ? unitsJudged(inc, n, seems) : unitsNeeded(n, clamp01(seems + caution));
        const Operation* op = w.law.enabled ? operationAt(inc.id) : nullptr;
        if (asked)
            missing = static_cast<int>(n.base);
        else if (op)
            missing = cap == Capability::Tactical ? op->specialists : op->crews;         // the commander has decided that
        if (const Scene* s = i == 0 ? sceneOf(inc.id) : nullptr) missing += s->requests; // asked for by the crew on scene
        if (w.society.enabled && cap == Capability::Medical) missing = std::max(missing, std::min(3, waitingPatients(inc.id)));
        for (Id u : inc.units)
            if (provides(at(w.vehicles, at(w.units, u).vehicle).kind, cap) &&
                at(w.agencies, at(w.units, u).agency).can[idx(cap)] &&
                !isAircraft(at(w.vehicles, at(w.units, u).vehicle).kind)) // comes on top, see askAir
                --missing;
        int help = 0;
        while (missing-- > 0) {
            Id best = kNone;
            double bestScore = -1e18;
            for (const auto& u : w.units) {
                if (u.incident != kNone ||
                    (u.status != UnitStatus::Station && u.status != UnitStatus::Patrolling && u.status != UnitStatus::Returning))
                    continue;
                if (u.ending || (u.status == UnitStatus::Station && !crewTogether(u)) || heldBack(u, inc.id)) continue;
                // In a campaign the response teams wait for operations.
                if (w.campaign.on && cap != Capability::Tactical &&
                    at(w.vehicles, u.vehicle).kind == VehicleKind::ArmouredResponse)
                    continue;
                const Agency& ag = at(w.agencies, u.agency);
                if (!ag.can[idx(cap)] || !provides(at(w.vehicles, u.vehicle).kind, cap)) continue;
                if (isAircraft(at(w.vehicles, u.vehicle).kind)) continue;
                double penalty = 0;
                if (ag.id != lead.id) {
                    bool claimant = false;
                    for (const auto& c : claims) claimant |= c.agency == ag.id;
                    const double cooperation = at(lead.cooperation, ag.id);
                    if (!claimant && !w.law.enabled && cooperation * (0.5 + effectOf(ag, Policy::MutualAid)) < 0.3)
                        continue; // no agreement strong enough
                    if (w.law.enabled && !mayAssist(inc, ag, cap, claimant)) continue;
                    penalty = claimant ? 2 : 10 - 6 * cooperation;
                }
                double x, y, heading;
                vehiclePosition(at(w.vehicles, u.vehicle), x, y, heading);
                const double metres = std::abs(x - at(w.nodes, inc.node).x) + std::abs(y - at(w.nodes, inc.node).y);
                double skill = 0, fatigue = 0;
                for (Id p : u.crew) skill += at(w.people, p).skill, fatigue += at(w.people, p).fatigue;
                const double crew = std::max<double>(1, static_cast<double>(u.crew.size()));
                // Interrupting a crew has a price, but never so high that a distant free crew is sent to something nearby.
                const double interruption = u.duty == Duty::Break      ? 1.5
                                            : u.duty == Duty::Briefing ? 1.0
                                            : u.duty == Duty::Standby  ? 0
                                                                       : 0.4;
                double score =
                    -metres / 1000 - penalty - interruption + 2 * skill / crew - 1.5 * fatigue / crew; // roughly minutes
                if (specialistOf(u) >= 0) score -= 4; // kept back for the work that only they can do
                if (op && std::count(op->units.begin(), op->units.end(), u.id)) score += 1000;
                if (score > bestScore) bestScore = score, best = u.id;
            }
            if (best == kNone) {
                // Nobody of their own: the duty officer picks up the telephone, once for each kind of crew.
                if (!w.law.enabled || !lead.can[idx(cap)] || help++ || !askAssistance(lead.id, &inc, cap)) break;
                ++missing;
                continue;
            }
            Unit& u = at(w.units, best);
            if (w.law.enabled && u.agency != lead.id) {
                if (Plea* p = agreementFor(inc, u.agency)) ++p->crews;
                if (emergency()) ++w.law.emergencies.back().crews;
            }
            commit(inc, best);
        }
    }
    askAir(inc);
}

void Simulation::incidentUpdate(Id id) {
    if (at(w.incidents, id).status != IncidentStatus::Reported && at(w.incidents, id).status != IncidentStatus::OnScene) return;
    Rng& r = rng(Stream::Events);
    bool held = false;
    if (w.society.enabled) {
        patientsWait(id);
        for (Id u : std::vector<Id>(at(w.incidents, id).units))
            if (at(w.units, u).status == UnitStatus::OnScene) crewLooks(u);
        held = assemblyHolds(at(w.incidents, id)) || operationHolds(at(w.incidents, id)) || clashHolds(at(w.incidents, id));
        held |= sceneHolds(at(w.incidents, id));
        held |= searchHolds(at(w.incidents, id));
        held |= engagementAt(id) != nullptr;
    }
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
                const double support = 1 + 0.15 * (u.briefing - 0.6) + 0.4 * (commandOf(ag, Branch::Patrol) - 0.6);
                power += (0.5 + skill / std::max<double>(1, static_cast<double>(u.crew.size()))) *
                         (0.85 + 0.3 * (o ? o->crisis : 0.3)) * support * est::Establishment(*this).crewFactor(inc, u);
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
        finished &= !held;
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
        if (w.regional.enabled) {
            regionalCrowd(inc);
            regionalCare(inc);
            for (Id uid : inc.units) {
                const Unit& u = at(w.units, uid);
                if (u.status == UnitStatus::OnScene) regionalReport(inc, u.agency, true);
            }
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
            bool needed = sceneNeeds(id, u) || supportNeeds(id, uid) || engagementAt(id);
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
        if (w.now - inc.reported > kGiveUp && !held) {
            closeIncident(inc, IncidentStatus::Expired, "ended without an adequate response");
            return;
        }
        // Crews can be hurt when an incident is violent. Equipment, training and restraint decide how that ends, and a calmer
        // scene is a safer one.
        if (present && !t.lawful && !personal(t) &&
            !engagementAt(id)) { // those between two people have their own rules, see contactStep
            const Scene* scene = sceneOf(id);
            est::Establishment(*this).contact(inc, !scene                              ? 1
                                                   : scene->approach == Approach::Hold ? 0.3
                                                                                       : 0.4 + 1.1 * scene->tension);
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
    if (w.society.enabled) {
        if (personal(t)) return;
        const Id assembly = assemblyOf(id);
        if (assembly == kNone || !at(w.society.assemblies, assembly).disorder || at(w.society.assemblies, assembly).reported)
            return;
        at(w.society.assemblies, assembly).reported = true;
    } else if (w.regional.enabled && t.lawful) {
        const auto found = std::find_if(w.regional.gatherings.begin(), w.regional.gatherings.end(),
                                        [&](const Gathering& g) { return g.incident == id; });
        if (found == w.regional.gatherings.end() || found->disorderReported ||
            std::none_of(found->members.begin(), found->members.end(), [](const CrowdMember& m) { return m.disorder; }))
            return;
        found->disorderReported = true;
    } else if (!r.chance(std::max(0.0, p))) {
        return;
    }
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
    const Place* spot = w.society.enabled ? spotOf(id) : nullptr;
    if (spot) call_.active = true, call_.place = *spot;
    createIncident(type, district, severity, id, edge, building);
    call_ = {};
}

void Simulation::closeIncident(Incident& inc, IncidentStatus status, const std::string& outcome) {
    const IncidentTypeDef& t = def(inc);
    inc.status = status;
    inc.outcome = outcome;
    inc.closed = w.now;
    regionalCrowd(inc, true);
    regionalCare(inc, true);
    if (w.society.enabled) {
        patientsLeft(inc.id);
        operationOver(inc.id);
        supportsOver(inc.id);
        auto& spots = w.society.spots;
        if (!controlled(inc.id)) { // otherwise the place still matters
            spots.erase(std::remove_if(spots.begin(), spots.end(), [&](const Spot& s) { return s.incident == inc.id; }),
                        spots.end());
            for (const auto& c : w.emergency.crashes)
                if (c.incident == inc.id)
                    for (const auto& p : c.parties)
                        if (at(w.vehicles, p.vehicle).place.kind == PlaceKind::Point) strand(p.vehicle);
        }
        std::vector<Id> waiting;
        for (const auto& c : w.civilians)
            if (soul(c.id).errand == Errand::Report && soul(c.id).task == inc.id && !inContact(c.id)) waiting.push_back(c.id);
        for (Id c : waiting) goHome(c);
        if (t.key == "missing_person" && !searchFor(inc.id))
            for (const auto& c : w.civilians)
                if (soul(c.id).errand == Errand::Missing && soul(c.id).task == inc.id) goHome(c.id);
    }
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
    const bool rough =
        !t.lawful && !(w.society.enabled && t.needs[0].capability == "medical") && inc.severity > 0.35 && t.confidenceCost > 0;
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
    failureLookedAt(inc);
    if (w.law.enabled && caseOf(id) != kNone) {
        // the file is open already
    } else if (t.key == "financial_crime" || r.chance(t.investigationChance * (0.4 + inc.severity)))
        openInvestigation(inc);
    if (Official* o = chief(lead); o && inc.severity > 0.6)
        remember(*o, good ? "crisis_resolved" : "crisis_lost", good ? 0.35 : -0.6, inc.severity);
    est::Establishment(*this).incidentClosed(inc, good);
    const std::vector<Id> stay = sceneKeeps(id, units);
    for (Id u : units)
        if (!std::count(stay.begin(), stay.end(), u)) releaseUnit(u);
}

// Regional activity uses its own deterministic stream. No ministerial command drives these systems.
void Simulation::regionalFound() {
    auto& region = w.regional;
    if (!w.scenario.regional() || typeIndex("financial_crime") == kNone) return;
    region.enabled = true;
    region.rng.state = w.seed ^ 0x726567696f6e616cull;
    std::vector<std::vector<Id>> residents(w.districts.size());
    for (const auto& c : w.civilians) at(residents, at(w.buildings, c.home).district).push_back(c.id);
    for (Id district = 0; district < sizeOf(residents); ++district) {
        auto& local = at(residents, district);
        if (local.size() < 3) continue;
        CrimeNetwork group;
        group.district = district;
        group.influence = region.rng.range(0.35, 0.75);
        const int count = std::min(sizeOf(local), region.rng.between(3, 6));
        for (int i = 0; i < count; ++i) {
            const Id choice = region.rng.index(sizeOf(local));
            group.members.push_back(at(local, choice));
            at(local, choice) = local.back();
            local.pop_back();
        }
        region.networks.push_back(std::move(group));
    }
}

void Simulation::regionalDay() {
    auto& region = w.regional;
    if (!region.enabled) return;
    // A case consumes ordinary investigation capacity. The hidden network association is not a finding;
    // only a completed, supported investigation can affect influence or appear in the briefing.
    for (auto& link : region.links) {
        if (link.reviewed) continue;
        const auto found = std::find_if(w.investigations.begin(), w.investigations.end(),
                                        [&](const Investigation& v) { return v.incident == link.incident && !v.open; });
        if (found == w.investigations.end()) continue;
        link.reviewed = true;
        link.supported = found->substantiated && found->evidence >= 0.55;
        if (link.supported) {
            auto& group = at(region.networks, link.network);
            ++group.findings;
            group.influence = clamp01(group.influence - 0.18);
        }
    }
    if (w.scenario.tuning.incidentRate <= 0 || w.society.enabled) return; // characters make their own plans, see networksDay
    const Id financial = typeIndex("financial_crime");
    for (Id id = 0; id < sizeOf(region.networks); ++id) {
        auto& group = at(region.networks, id);
        const District& district = at(w.districts, group.district);
        int available = 0;
        for (Id member : group.members) {
            const auto& c = at(w.civilians, member);
            available += atLarge(c);
        }
        group.influence = clamp01(group.influence + 0.006 * (1 - district.confidence));
        const double activity = group.influence * available / std::max(1, sizeOf(group.members));
        if (financial == kNone || !region.rng.chance(0.48 * activity * std::clamp(2 - w.economyIndex, 0.5, 1.5))) continue;
        const Id incident = createIncident(financial, group.district, region.rng.range(0.2, 0.65));
        region.links.push_back({incident, id});
    }
}

void Simulation::regionalIncident(Incident& inc) {
    auto& region = w.regional;
    if (!region.enabled) return;
    const auto& t = def(inc);
    Rng& r = region.rng;
    if (t.key == "property_crime" && !w.society.enabled) {
        for (Id i = 0; i < sizeOf(region.networks); ++i) {
            const auto& group = at(region.networks, i);
            if (group.district == inc.district && r.chance(0.6 * group.influence)) {
                region.links.push_back({inc.id, i});
                break;
            }
        }
    }
    if (w.society.enabled && !call_.active) {
        if (t.key == "medical_emergency") {
            const Id incident = inc.id;
            const double severity = inc.severity;
            if (const Id ill = fallsIll(inc.district); ill != kNone) {
                const Id patient = newPatient(ill, severity, incident);
                if (patient == kNone) return;
                Incident& stored = at(w.incidents, incident);
                const Place where = at(w.civilians, ill).body.at;
                stored.node = where.id, stored.edge = at(w.nodes, where.id).edges[0];
                w.society.spots.push_back({incident, where});
            }
            return;
        }
        if (goesMissing(inc.id)) return;
    }
    if (t.lawful && !w.society.enabled) {
        Gathering gathering;
        gathering.incident = inc.id;
        const Node& node = at(w.nodes, inc.node);
        for (auto& c : w.civilians) {
            if (sizeOf(gathering.members) >= 28) break;
            if (c.state != CivilianState::Home && c.state != CivilianState::Leisure) continue;
            double x, y, heading;
            bodyPosition(c.body, x, y, heading);
            if (std::hypot(x - node.x, y - node.y) > 650 || !r.chance(0.3 + 0.4 * c.bravery)) continue;
            CrowdMember m;
            m.civilian = c.id;
            const double interest = r.uniform();
            m.intent = interest < 0.08 + 0.12 * (1 - c.trust) ? CrowdIntent::Disrupt
                       : interest < 0.4                       ? CrowdIntent::Observe
                                                              : CrowdIntent::Participate;
            m.agitation = clamp01(r.range(0.02, 0.25) + (m.intent == CrowdIntent::Disrupt ? 0.35 : 0));
            gathering.members.push_back(m);
            // Attendees leave their previous activities and reach the gathering through an ordinary walk.
            ++c.chain;
            civilianLeave(c);
            c.state = CivilianState::Travelling;
            c.destinationState = CivilianState::Gathering;
            c.destination = kNone;
            c.mode = TravelMode::Walk;
            ++c.trips;
            ++w.tripsByMode[idx(TravelMode::Walk)];
            const double offset = 8 + 0.85 * sizeOf(gathering.members);
            journey(MoverKind::Civilian, c.id, {PlaceKind::Point, inc.node, node.x + offset, node.y + 8, 0}, TravelMode::Walk);
        }
        region.gatherings.push_back(std::move(gathering));
    }
    if (t.key != "traffic_collision") return;
    // A statistically generated collision can involve a real car only if it is actually travelling on this road.
    // Otherwise record the background-population call without fabricating an individual victim.
    std::vector<Id> drivers;
    const auto alone = [&](const Mover& m) { // the two who are nearest to each other meet
        double x, y, h, nearest = 1e9;
        moverPosition(m, x, y, h);
        for (const auto& o : w.movers) {
            if (&o == &m || !o.active || o.kind == MoverKind::Unit || o.vehicle == kNone) continue;
            double a, b;
            moverPosition(o, a, b, h);
            nearest = std::min(nearest, std::hypot(a - x, b - y));
        }
        return nearest;
    };
    for (const auto& m : w.movers)
        if (m.active && m.kind == MoverKind::Civilian && m.mode == TravelMode::Drive && m.on == inc.edge && m.vehicle != kNone &&
            at(w.vehicles, m.vehicle).status == VehicleStatus::Available)
            drivers.push_back(m.owner);
    if (drivers.empty()) return;
    Id first = at(drivers, r.index(sizeOf(drivers)));
    double close = alone(at(w.movers, at(w.civilians, first).mover));
    for (Id d : drivers)
        if (const double q = alone(at(w.movers, at(w.civilians, d).mover)); q < close - 1) close = q, first = d;
    collide(inc, at(w.civilians, first).mover);
}

bool Simulation::regionalCrowd(Incident& inc, bool ending) {
    auto& region = w.regional;
    if (!region.enabled || !def(inc).lawful) return false;
    const auto found = std::find_if(region.gatherings.begin(), region.gatherings.end(),
                                    [&](const Gathering& g) { return g.incident == inc.id; });
    if (found == region.gatherings.end() || found->closed) return false;
    const Scene* scene = sceneOf(inc.id);
    const double tension = scene ? scene->tension : 0.25;
    const bool dialogue = scene && scene->approach == Approach::Dialogue;
    bool disorder = false;
    for (auto& member : found->members) {
        if (member.departed) continue;
        Civilian& c = at(w.civilians, member.civilian);
        if (c.state == CivilianState::Hospital || c.state == CivilianState::AwaitingCare) {
            member.departed = true;
            continue;
        }
        const bool present = c.state == CivilianState::Gathering;
        if (!present && !ending) continue;
        if (present && !ending) {
            const double friction = tension * (1 - c.trust) * 0.09 + region.rng.range(-0.028, 0.028);
            const double calming = (dialogue ? 0.07 : 0.015) * (0.5 + c.empathy);
            member.agitation = clamp01(member.agitation + friction - calming);
            if (member.intent == CrowdIntent::Disrupt && member.agitation > 0.76 &&
                region.rng.chance(0.12 * (member.agitation - 0.65)))
                member.disorder = true;
            disorder |= member.disorder;
            if (!region.rng.chance(0.012 + tension * (1 - c.bravery) * 0.035 + (dialogue ? 0.012 : 0))) continue;
        }
        member.departed = true;
        if (present || (c.state == CivilianState::Travelling && c.destinationState == CivilianState::Gathering)) {
            abandonJourney(c.body);
            c.mover = kNone;
            civilianTravel(c, c.home, CivilianState::Home);
        }
    }
    found->closed = ending;
    return disorder;
}

void Simulation::regionalCare(Incident& inc, bool ending) {
    auto& region = w.regional;
    if (!region.enabled || w.society.enabled) return; // patients there are cared for one by one
    bool medical = false;
    for (Id uid : inc.units) {
        const Unit& u = at(w.units, uid);
        medical |= u.status == UnitStatus::OnScene && at(w.agencies, u.agency).can[idx(Capability::Medical)] &&
                   provides(at(w.vehicles, u.vehicle).kind, Capability::Medical);
    }
    for (auto& collision : region.collisions) {
        if (collision.incident != inc.id || !collision.injured || collision.admitted || (!medical && !ending)) continue;
        Civilian& c = at(w.civilians, collision.driver);
        if (c.state != CivilianState::AwaitingCare) continue;
        const Id hospital = nearestHospital(c.node);
        const double waiting = static_cast<double>(w.now - inc.created) / kHour;
        // A late response has lasting effects. Transport here is an event-based transfer, not a simulated ambulance passenger.
        c.body.health = std::max(0.1, c.body.health - std::min(0.2, waiting * 0.03));
        if (hospital != kNone) {
            c.body.at = {PlaceKind::Building, hospital};
            c.node = at(w.buildings, hospital).node;
            civilianEnter(c, hospital);
        }
        c.state = CivilianState::Hospital;
        collision.treated = w.now;
        collision.admitted = true;
        collision.medicalResponse = medical;
        schedule(w.now + static_cast<SimTime>((0.5 + 8 * (1 - c.body.health) + std::min(2.0, waiting * 0.1)) * kDay),
                 EventType::CivilianRecovered, c.id);
    }
}

void Simulation::regionalReport(const Incident& inc, Id agency, bool observed) {
    auto& region = w.regional;
    if (!region.enabled || agency == kNone || inc.status == IncidentStatus::Undetected) return;
    auto found = std::find_if(region.reports.begin(), region.reports.end(),
                              [&](const AgencyReport& r) { return r.incident == inc.id && r.agency == agency; });
    if (found == region.reports.end()) {
        region.reports.push_back({inc.id, agency, inc.reportedType, w.now, w.now, inc.reportedSeverity, inc.certainty, observed,
                                  inc.reportedType, inc.reportedSeverity, inc.certainty});
        found = region.reports.end() - 1;
    }
    if (!observed) return;
    found->observed = true;
    found->updated = w.now;
    found->type = inc.type;
    found->severity = inc.severity;
    found->certainty = 1;
}

void Simulation::regionalHour() {
    auto& region = w.regional;
    if (!region.enabled) return;
    // Only responding institutions and the lead receive incident-specific knowledge.
    // Dispatch sharing is delayed, and an agency without a crew present cannot independently verify it.
    for (const auto& inc : w.incidents) {
        if (inc.status == IncidentStatus::Undetected || inc.lead == kNone || def(inc).administrative) continue;
        if (inc.closed && w.now - inc.closed > kHour) continue;
        if (w.now - inc.reported >= kHour) {
            for (Id agency : inc.assisting) regionalReport(inc, agency, false);
            // The lead can adopt a corroborated update, but never label another agency's observation as its own.
            const AgencyReport* evidence = nullptr;
            AgencyReport* lead = nullptr;
            for (auto& report : region.reports) {
                if (report.incident != inc.id) continue;
                if (report.agency == inc.lead)
                    lead = &report;
                else if (report.observed && w.now - report.received >= 30 * kMinute &&
                         at(at(w.agencies, report.agency).cooperation, inc.lead) >= 0.3)
                    evidence = &report;
            }
            if (lead && evidence && !lead->observed && lead->certainty < evidence->certainty) {
                lead->type = evidence->type;
                lead->severity = evidence->severity;
                lead->certainty = evidence->certainty;
                lead->updated = w.now;
            }
        }
    }
    RegionalBrief brief;
    brief.at = w.now;
    for (const auto& report : region.reports) {
        const Incident& inc = at(w.incidents, report.incident);
        if (report.agency != inc.lead || w.now - report.received < 30 * kMinute || (inc.closed && w.now - inc.closed > kDay))
            continue;
        ++brief.reported;
        brief.serious += report.severity >= 0.6;
        brief.uncertain += report.certainty < 0.8;
    }
    for (const auto& v : w.investigations)
        if (v.open && (def(at(w.incidents, v.incident)).key == "financial_crime" ||
                       def(at(w.incidents, v.incident)).key == "property_crime"))
            ++brief.inquiries;
    for (const auto& link : region.links) brief.linkedFindings += link.supported;
    region.brief = brief;
}

} // namespace metro
