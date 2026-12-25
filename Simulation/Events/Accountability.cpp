// SPDX-License-Identifier: Apache-2.0
// Investigations, institutional misconduct, conflicting intelligence and interagency disputes.
#include "World/Simulation.h"

#include <algorithm>

namespace metro {

void Simulation::openInvestigation(const Incident& inc) {
    const IncidentTypeDef& t = def(inc);
    Investigation v;
    v.id = sizeOf(w.investigations);
    v.incident = inc.id;
    v.subjectAgency = inc.subject;
    v.subjectPerson = inc.subjectPerson;
    v.accountability = t.administrative;
    v.opened = w.now;
    v.effort = t.administrative ? 5 + 18 * inc.severity : 5 + 35 * inc.severity;
    v.evidence = clamp01(rng(Stream::Events).normal(0.55, 0.15));

    // An agency should not investigate itself when somebody else can do it.
    Id best = kNone;
    double score = -1e9;
    for (const auto& ag : w.agencies) {
        if (!ag.can[idx(Capability::Investigation)] && !ag.can[idx(Capability::Intelligence)]) continue;
        const double s = (ag.id == inc.lead ? 1 : 0) + effectOf(ag, Policy::InvestigationFocus) -
                         (t.administrative && ag.id == inc.subject ? 5 : 0);
        if (s > score) score = s, best = ag.id;
    }
    v.agency = best == kNone ? inc.lead : best;
    if (t.administrative && v.agency == inc.subject) v.evidence *= 0.6;
    v.title = t.label + " in " + at(w.districts, inc.district).name;
    if (t.key == "misconduct") v.title = "Alleged misconduct in the " + at(w.agencies, inc.subject).shortName;
    if (t.key == "interagency_dispute")
        v.title = "Dispute between " + at(w.agencies, inc.lead).shortName + " and " + at(w.agencies, inc.subject).shortName;
    if (t.key == "intelligence_conflict")
        v.title =
            "Conflicting assessments: " + at(w.agencies, inc.lead).shortName + " and " + at(w.agencies, inc.subject).shortName;
    w.investigations.push_back(std::move(v));
}

void Simulation::accountabilityHour() {
    Rng& r = rng(Stream::Institutions);
    const Id misconduct = typeIndex("misconduct"), conflict = typeIndex("intelligence_conflict");
    // Cases follow from what officers did and who noticed. Without individual officers they arise at random.
    if (minds())
        for (size_t i = w.conduct.size() > 64 ? w.conduct.size() - 64 : 0; i < w.conduct.size(); ++i)
            if (const Conduct& c = w.conduct[i]; c.known && !c.closed && c.investigation == kNone) openConductCase(c.id);
    for (Id a = 0; a < sizeOf(w.agencies) && !minds(); ++a) {
        const double culture = at(w.agencies, a).culture;
        const double openness = effectOf(at(w.agencies, a), Policy::Transparency);
        const double rate =
            headcount(at(w.agencies, a)) * 0.00004 * (1.2 - culture) * (0.6 + 0.6 * openness); // openness surfaces more cases
        const bool happens = r.chance(rate);
        if (!happens || misconduct == kNone) continue;
        // The least principled of a few random serving members.
        Id person = kNone;
        for (int k = 0; k < 40; ++k) {
            const Id p = r.index(sizeOf(w.people));
            if (at(w.people, p).agency != a || at(w.people, p).status != PersonStatus::Active) continue;
            if (person == kNone || at(w.people, p).integrity < at(w.people, person).integrity) person = p;
        }
        if (person == kNone) continue;
        const Id district = at(w.buildings, at(w.agencies, a).facilities[0]).district;
        const Id id = createIncident(misconduct, district, r.range(0.1, 0.9));
        Incident& inc = at(w.incidents, id);
        inc.lead = inc.subject = a;
        inc.subjectPerson = person;
        ++at(w.people, person).complaints;
        ++at(w.agencies, a).stats.misconduct;
        openInvestigation(inc);
        log(LogCategory::Accountability, 1, "A complaint is lodged about conduct in the " + at(w.agencies, a).shortName + ".", a,
            id);
    }

    // Two services studying the same threat may reach different conclusions.
    std::vector<Id> analysts;
    for (const auto& ag : w.agencies)
        if (ag.can[idx(Capability::Intelligence)] || ag.can[idx(Capability::Investigation)]) analysts.push_back(ag.id);
    const double u = r.uniform();
    if (analysts.size() < 2 || conflict == kNone) return;
    const Id a = at(analysts, r.index(sizeOf(analysts)));
    Id b = at(analysts, r.index(sizeOf(analysts)));
    if (a == b) return;
    if (u >= 0.0016 * static_cast<double>(analysts.size()) * (1.2 - at(at(w.agencies, a).cooperation, b))) return;
    const Id district = r.index(sizeOf(w.districts));
    const double severity = r.range(0.2, 0.8);
    const Id id = createIncident(conflict, district, severity);
    Incident& inc = at(w.incidents, id);
    inc.lead = a;
    inc.subject = b;
    openInvestigation(inc);
    log(LogCategory::Accountability, 1,
        at(w.agencies, a).shortName + " and " + at(w.agencies, b).shortName + " submit conflicting threat assessments for " +
            at(w.districts, inc.district).name + ".",
        a, id);
}

void Simulation::investigationsDay() {
    std::vector<int> open(w.agencies.size(), 0);
    for (const auto& v : w.investigations) at(open, v.agency) += v.open;
    Rng& r = rng(Stream::Institutions);
    for (auto& v : w.investigations) {
        if (!v.open) continue;
        const Agency& ag = at(w.agencies, v.agency);
        const Official* o = chief(ag);
        // An agency works a limited number of cases at full pace; a longer list slows all of them.
        const double focus = 0.4 + 1.2 * effectOf(ag, Policy::InvestigationFocus);
        const double capacity = 3 + 0.2 * headcount(ag) * focus;
        v.progress += focus * (0.6 + 0.6 * (o ? o->leadership : 0.3)) * std::min(1.0, capacity / at(open, v.agency));
        if (v.progress < v.effort) continue;

        v.open = false;
        v.closed = w.now;
        Incident& inc = at(w.incidents, v.incident);
        const std::string& key = def(inc).key;
        const bool individual = minds() && key == "misconduct" && conductFinding(v, inc);
        if (!individual) v.substantiated = r.chance(clamp01(0.15 + 0.75 * v.evidence));
        District& d = at(w.districts, inc.district);
        if (individual) {
            // settled above, on the facts of the case
        } else if (key == "misconduct") {
            Agency& subject = at(w.agencies, v.subjectAgency);
            Person& p = at(w.people, v.subjectPerson);
            const double openness = effectOf(subject, Policy::Transparency);
            if (v.substantiated) {
                const bool dismissed = inc.severity > 0.6 && p.official == kNone && p.unit == kNone;
                if (p.status < PersonStatus::Retired) {
                    if (dismissed) {
                        p.status = PersonStatus::Dismissed;
                        ++subject.stats.left;
                    } else if (p.status == PersonStatus::Active && p.unit == kNone) {
                        p.status = PersonStatus::Suspended;
                        p.statusUntil = w.now + 30 * kDay;
                        schedule(p.statusUntil, EventType::PersonRecovered, p.id);
                    }
                }
                v.finding = std::string("Substantiated. ") +
                            (dismissed ? "The member was dismissed." : "Disciplinary measures were taken.");
                const double harm = 0.05 * inc.severity * (1.2 - openness); // handled in the open, it costs less trust
                subject.reputation = clamp01(subject.reputation - harm);
                d.confidence = clamp01(d.confidence - 0.5 * harm);
                subject.culture = clamp01(subject.culture + 0.01);
            } else {
                v.finding = "Not substantiated on the available evidence.";
            }
        } else if (key == "interagency_dispute") {
            const double gain = v.substantiated ? 0.05 : 0.01;
            double& x = at(at(w.agencies, inc.lead).cooperation, inc.subject);
            x = clamp01(x + gain);
            at(at(w.agencies, inc.subject).cooperation, inc.lead) = x;
            v.finding = v.substantiated ? "Mandates clarified; both agencies accept the ruling."
                                        : "No agreement on the mandate; the question stays open.";
        } else if (key == "intelligence_conflict") {
            const Id right = r.chance(0.5) ? inc.lead : inc.subject;
            v.finding = v.substantiated
                            ? "The assessment by the " + at(w.agencies, right).shortName + " was the better supported."
                            : "The evidence does not settle the disagreement.";
            if (v.substantiated) at(w.agencies, right).reputation = clamp01(at(w.agencies, right).reputation + 0.01);
        } else {
            v.finding = v.substantiated ? "Responsibility established; the case was referred to the courts."
                                        : "The case was closed without establishing responsibility.";
            d.confidence = clamp01(d.confidence + (v.substantiated ? 0.004 : -0.001));
        }
        if (inc.status == IncidentStatus::Administrative) {
            inc.status = IncidentStatus::Resolved;
            inc.closed = w.now;
            inc.outcome = v.finding;
        }
        log(LogCategory::Accountability, v.accountability ? 1 : 0, "Report delivered: " + v.title + ". " + v.finding, v.agency,
            v.incident);
    }
}

} // namespace metro
