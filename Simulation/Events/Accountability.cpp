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
        // An offence is investigated by a service that may lead in such a matter.
        if (w.law.enabled && !t.administrative && section("leads", t.key) && !section("leads", t.key, &ag)) continue;
        const double s = (ag.id == inc.lead ? 1 : 0) + effectOf(ag, Policy::InvestigationFocus) -
                         (t.administrative && ag.id == inc.subject ? 5 : 0);
        if (s > score) score = s, best = ag.id;
    }
    v.agency = best == kNone ? inc.lead : best;
    if (t.administrative && v.agency == inc.subject) v.evidence *= 0.6;
    // Serious conduct cases and disputes go to the commission, which belongs to no agency, while it has the means.
    const bool serious = (t.key == "misconduct" && inc.severity > 0.55) || (t.key == "interagency_dispute" && inc.severity > 0.6);
    if (serious && w.oversight.funding > 0.05) {
        v.oversight = true;
        v.agency = kNone;
        v.evidence = clamp01(v.evidence + 0.2 * w.oversight.funding);
        ++w.oversight.cases;
    }
    // Reports that nobody has written are evidence that nobody can use.
    if (v.agency != kNone && !t.administrative) {
        const Agency& holder = at(w.agencies, v.agency);
        v.evidence *= 1 - 0.2 * std::min(1.0, holder.backlog / std::max(1.0, 1.5 * holder.authorisedStrength));
    }
    assignInvestigator(v);
    v.title = t.label + " in " + at(w.districts, inc.district).name;
    if (t.key == "misconduct") v.title = "Alleged misconduct in the " + at(w.agencies, inc.subject).shortName;
    if (t.key == "interagency_dispute")
        v.title = "Dispute between " + at(w.agencies, inc.lead).shortName + " and " + at(w.agencies, inc.subject).shortName;
    if (t.key == "intelligence_conflict")
        v.title =
            "Conflicting assessments: " + at(w.agencies, inc.lead).shortName + " and " + at(w.agencies, inc.subject).shortName;
    w.investigations.push_back(std::move(v));
    openFile(w.investigations.back());
    sceneToFile(w.investigations.back());
}

void Simulation::assignInvestigator(Investigation& v) {
    v.investigator = kNone;
    if (v.agency == kNone) return;
    double score = -1e9;
    for (const auto& p : w.people) {
        if (p.agency != v.agency || p.branch != Branch::Investigation || p.status != PersonStatus::Active) continue;
        int load = 0;
        for (size_t i = w.investigations.size() > 400 ? w.investigations.size() - 400 : 0; i < w.investigations.size(); ++i)
            load += w.investigations[i].open && w.investigations[i].investigator == p.id;
        if (const double s = p.skill - 0.12 * load; s > score) score = s, v.investigator = p.id;
    }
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
        const double rate = headcount(at(w.agencies, a)) * 0.00004 * (1.2 - culture) *
                            (0.6 + 0.6 * openness) *                   // openness surfaces more cases
                            (1.3 - 0.6 * at(w.agencies, a).vigilance); // early intervention prevents some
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
    Id a = at(analysts, r.index(sizeOf(analysts)));
    Id b = at(analysts, r.index(sizeOf(analysts)));
    if (a == b) return;
    if (u >=
        (w.law.enabled ? 2.5 : 1) * 0.0016 * static_cast<double>(analysts.size()) * (1.2 - at(at(w.agencies, a).cooperation, b)))
        return;
    Id district = r.index(sizeOf(w.districts));
    const double severity = r.range(0.2, 0.8);
    // With characters there has to be something that they really disagree about.
    if (w.law.enabled && !assessmentsClash(a, b, district)) return;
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
    int held = 0; // by the commission
    for (const auto& v : w.investigations)
        if (v.open) ++(v.agency == kNone ? held : at(open, v.agency));
    // An open case takes about two and a half hours of an investigator's day at full pace. Beyond the detectives' own time an
    // agency can spare five hours a day; a joint operation makes everybody's time go further.
    std::vector<double> pace(w.agencies.size(), 0);
    for (auto& ag : w.agencies) {
        double help = 1;
        for (const auto& j : w.jointOperations)
            if (!j.complete && (j.a == ag.id || j.b == ag.id)) help = 1.25;
        const double need = 150.0 * std::max(1, at(open, ag.id));
        at(pace, ag.id) = std::min(1.0, (300 + ag.caseMinutes * help) / need);
        ag.caseMinutes = std::min(std::max(0.0, ag.caseMinutes - need), 1200.0);
    }
    Rng& r = rng(Stream::Institutions);
    for (auto& v : w.investigations) {
        if (!v.open) continue;
        const double before = v.progress;
        if (v.oversight) {
            v.progress += (0.3 + 1.4 * w.oversight.funding) * std::min(1.0, (1 + 10 * w.oversight.funding) / held);
        } else {
            const Agency& ag = at(w.agencies, v.agency);
            const auto lost = [&](Id p) {
                return p == kNone || at(w.people, p).status != PersonStatus::Active || at(w.people, p).agency != v.agency ||
                       at(w.people, p).branch != Branch::Investigation;
            };
            if (lost(v.investigator)) assignInvestigator(v);
            const double skill = v.investigator == kNone ? 0.3 : at(w.people, v.investigator).skill;
            const double focus = 0.4 + 1.2 * effectOf(ag, Policy::InvestigationFocus);
            v.progress += focus * (0.55 + 0.75 * commandOf(ag, Branch::Investigation)) * (0.7 + 0.5 * skill) * at(pace, ag.id);
        }
        // Where residents are characters, a case is not a matter of time but of what points to whom.
        const Id file = w.society.enabled && !v.accountability ? caseOf(v.incident) : kNone;
        if (file != kNone ? !caseDay(v, file, std::min(2.0, v.progress - before)) : v.progress < v.effort) continue;

        v.open = false;
        v.closed = w.now;
        Incident& inc = at(w.incidents, v.incident);
        const std::string& key = def(inc).key;
        const bool individual = minds() && key == "misconduct" && conductFinding(v, inc);
        if (file != kNone) {
            const Case& f = at(w.society.cases, file);
            v.substantiated = f.stage == CaseStage::Charged;
            v.evidence = f.suspect == kNone ? 0.1 : weightOf(f, f.suspect);
        } else if (!individual) {
            v.substantiated = r.chance(clamp01(0.15 + 0.75 * v.evidence));
        }
        District& d = at(w.districts, inc.district);
        if (v.oversight && v.substantiated) {
            ++w.oversight.findings;
            if (key == "misconduct") {
                Agency& subject = at(w.agencies, v.subjectAgency);
                recommend(subject,
                          effectOf(subject, Policy::Transparency) < 0.6 ? Policy::Transparency : Policy::RecruitmentStandards,
                          "a serious complaint was substantiated");
            }
        }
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
                        leaveService(p);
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
            // A ruling lasts: the next incident of the kind has a leader from the start.
            if (v.substantiated && inc.parent != kNone)
                setProtocol(at(w.incidents, inc.parent).lead,
                            at(w.incidents, inc.parent).lead == inc.lead ? inc.subject : inc.lead,
                            at(w.incidents, inc.parent).type, "after review");
            v.finding = v.substantiated ? "Mandates clarified; both agencies accept the ruling."
                                        : "No agreement on the mandate; the question stays open.";
        } else if (key == "intelligence_conflict") {
            Id right = r.chance(0.5) ? inc.lead : inc.subject;
            if (w.law.enabled) right = betterFounded(inc, right);
            v.finding = v.substantiated
                            ? "The assessment by the " + at(w.agencies, right).shortName + " was the better supported."
                            : "The evidence does not settle the disagreement.";
            if (v.substantiated) clashSettled(inc, right);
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
