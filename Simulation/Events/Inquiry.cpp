// SPDX-License-Identifier: Apache-2.0
// What becomes of a contested act by an officer. The truth is written down once, when it happens, and read by nobody but the
// people who were there: each gives an account coloured by what they saw, whom they trust and what they stand to lose. An inquiry
// hears accounts and nothing else, so it can fail to settle a matter, clear somebody wrongly or blame somebody wrongly.
#include "Establishment/Establishment.h"
#include "Intelligence/Threat.h"
#include "World/Identity.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr double kWrong[] = {0.08, 0.5, 0.72, 0.95, 0.4}; ///< how wrong an act of each nature looks to somebody who saw all of it
constexpr SimTime kMemoryOfFaults = 120 * kDay;
constexpr bool faulty(Nature n) { return n == Nature::Mistake || n == Nature::Negligence || n == Nature::Deliberate; }
constexpr bool grave(Nature n) { return n == Nature::Negligence || n == Nature::Deliberate; }
constexpr ConductKind kindOf(Nature n) {
    return n == Nature::Deliberate   ? ConductKind::ExcessiveFirmness
           : n == Nature::Negligence ? ConductKind::NeglectOfDuty
                                     : ConductKind::Misjudgement;
}
} // namespace

/// The same wrong decision is an honest mistake of somebody strained or untrained and negligence of somebody who was able to do
/// better and took no care.
Nature Simulation::natureOfError(Id person) const {
    const Person& p = at(w.people, person);
    const threat::Observer o = observerOf(person);
    const bool able = o.judgement > 0.5 && p.fatigue < 0.5 && (!minds() || officer(person).stress < 0.45);
    return able && o.duty < 0.5 ? Nature::Negligence : Nature::Mistake;
}

void Simulation::openInquiry(Inquiry q, const PoliceContact* k) {
    Society& s = w.society;
    Rng& r = s.rng;
    const Person& p = at(w.people, q.officer);
    const Agency& ag = at(w.agencies, p.agency);
    q.id = sizeOf(s.inquiries);
    q.agency = p.agency;
    q.opened = w.now;
    q.district = at(w.incidents, q.incident).district;
    const double wrong = kWrong[idx(q.truth)];
    est::Establishment e(*this);
    // How it looked from outside, to everybody alike. Lawful acts can look brutal and wrong ones harmless.
    const double glance = r.normal(0, 0.14 + 0.12 * q.harm);
    const double looked = clamp01(wrong + glance);
    const auto account = [&](Source source, Id person, double claim, double weight) {
        q.accounts.push_back({source, person, clamp01(claim), weight});
    };

    // The officer. A person of integrity admits an error; one who did wrong on purpose rarely does.
    const double honesty = clamp01(p.integrity + (minds() ? 0.2 * (officer(q.officer).deterrence - 0.5) : 0));
    const double candour = r.uniform(), haze = r.normal(0, 0.05);
    const bool lies = q.truth == Nature::Deliberate ? candour > 0.3 * honesty : grave(q.truth) && candour > honesty;
    account(Source::Officer, q.officer, lies ? 0.04 : wrong * (0.3 + 0.6 * honesty) + haze, 0.5);
    if (minds() && faulty(q.truth)) {
        q.conduct = lapse(q.officer, kindOf(q.truth), clamp01(0.25 + 0.5 * wrong * (0.5 + q.harm)), q.incident);
        if (lies) lapse(q.officer, ConductKind::FalseReport, 0.5, q.incident);
    }

    double x = 0, y = 0, h = 0;
    if (k) {
        bodyPosition(at(w.civilians, k->civilian).body, x, y, h);
        // Colleagues: loyalty and a culture of silence compete with honesty.
        int heard = 0;
        std::vector<Id> crew;
        for (const auto& v : k->views)
            if (v.officer != q.officer && v.sees) crew.push_back(v.officer);
        if (k->views.empty())
            for (Id c : at(w.units, k->unit).crew)
                if (c != q.officer) crew.push_back(c);
        for (Id c : crew) {
            if (++heard > 4) break;
            const double bondage = minds() ? std::max(0.0, trustIn(officer(c), q.officer)) : 0.2;
            const double loyal = clamp01(0.5 * bondage + 0.6 * (1 - ag.culture) + 0.5 * (0.7 - at(w.people, c).integrity));
            const double seen = 0.5 * (wrong + looked) + r.normal(0, 0.14);
            account(Source::Colleague, c, lerp(seen, 0.08, loyal), 0.4);
        }
        // Anybody else in the street who had a view of it.
        heard = 0;
        for (const auto& c : w.civilians) {
            if (heard >= 3) break;
            if (c.id == q.civilian || c.inside != kNone || !atLarge(c)) continue;
            double a, b, g;
            bodyPosition(c.body, a, b, g);
            const double away = std::hypot(a - x, b - y);
            if (away > 35 || !inSight(a, b, x, y)) continue;
            const double seen = looked + r.normal(0, 0.1 + 0.006 * away) + 0.3 * (0.5 - c.trust),
                         comes = 0.3 + 0.5 * soul(c.id).civic;
            if (!r.chance(comes)) continue;
            account(Source::Bystander, c.id, seen, 0.3);
            ++heard;
        }
        if (e.recorded(q.officer)) {
            const double shows = 0.4 * wrong + 0.6 * looked + r.normal(0, 0.06); // it shows one angle
            // Cameras fail, and where nobody asks questions, recordings also get lost.
            if (r.chance(0.4 + 0.55 * ag.culture)) account(Source::Recording, q.officer, shows, 1.1);
        }
    }
    if (q.about == About::Detention) { // the file shows how strong the grounds were
        const double shows = looked + r.normal(0, 0.12);
        account(Source::Record, kNone, shows, 0.7);
    }
    const Civilian& c = at(w.civilians, q.civilian);
    const double told = 0.6 * looked + 0.35 * (1 - c.trust) + 0.25 * (q.harm > 0) + r.normal(0, 0.12);
    if (q.about != About::Withdrawal) account(Source::Complainant, q.civilian, told, 0.35);

    q.independent = q.harm > lawful("independent_harm", 0.3) && w.oversight.funding > 0.05;
    const double days = q.independent ? r.range(12, 24) * (1.5 - w.oversight.funding) : r.range(4, 11);
    q.due = w.now + static_cast<SimTime>(std::min(days, lawful("inquiry_days", days)) * kDay);
    if (q.complaint) ++at(w.people, q.officer).complaints, ++s.stats.complaints;
    if (minds() && q.complaint) remember(q.officer, MemoryKind::Complaint, -0.3, 0.4, kNone);
    log(LogCategory::Accountability, 0,
        std::string(q.independent ? "The commission opens" : "The " + ag.shortName + " opens") + " an inquiry into " +
            nameOf(kAboutLabels, q.about) + " in " + at(w.districts, q.district).name + ".",
        q.agency, q.incident);
    s.inquiries.push_back(std::move(q));
}

/// A person complains because of how it felt to them. That can be with or without good reason, and many never do.
void Simulation::afterForce(PoliceContact& k, Nature truth, double harm) {
    Rng& r = w.society.rng;
    Civilian& c = at(w.civilians, k.civilian);
    const Character& p = soul(k.civilian);
    const double wrong = kWrong[idx(truth)];
    const double felt = clamp01(0.12 * k.force + 0.35 * k.hurt + 0.3 * (1 - c.trust) + 0.2 * p.anger + 0.4 * wrong - 0.35);
    const bool complains = r.chance(felt);
    c.trust = clamp01(c.trust - 0.03 * k.force - 0.1 * k.hurt - 0.2 * (wrong > 0.3));
    const Id where = at(w.incidents, k.incident).district;
    if (k.hurt && r.chance(0.12 * felt)) planAssembly(where, Cause::Policing); // people hear of it
    if (!complains && !(k.force == 2 && k.hurt)) return;                       // nobody asks
    Inquiry q;
    q.about = About::Force;
    q.officer = k.officer, q.civilian = k.civilian, q.incident = k.incident, q.contact = k.id;
    q.truth = truth, q.harm = harm, q.complaint = complains;
    openInquiry(std::move(q), &k);
}

/// Somebody was held or charged who turns out not to have done it. That alone does not make the arrest wrong.
void Simulation::detentionReview(const Custody& h, double evidence, bool charged) {
    Id responsible = kNone, contact = kNone;
    for (const auto& k : w.society.contacts)
        if (k.civilian == h.civilian && k.purpose == Purpose::Arrest) responsible = k.officer, contact = k.id;
    if (h.file != kNone)
        if (const Id v = at(w.society.cases, h.file).investigation;
            v != kNone && at(w.investigations, v).investigator != kNone &&
            (contact == kNone || at(w.society.contacts, contact).file != kNone))
            responsible = at(w.investigations, v).investigator;
    if (responsible == kNone || h.file == kNone) return;
    Inquiry q;
    q.about = About::Detention;
    q.officer = responsible, q.civilian = h.civilian, q.contact = contact;
    q.incident = at(w.society.cases, h.file).incident;
    q.truth = evidence > 0.4 ? Nature::NoFault : natureOfError(responsible);
    q.harm = charged ? 0.45 : 0.1;
    q.complaint = w.society.rng.chance(0.75 - 0.3 * at(w.civilians, h.civilian).trust);
    openInquiry(std::move(q), nullptr);
}

void Simulation::inquiriesDay() {
    auto& list = w.society.inquiries;
    for (size_t i = 0; i < list.size(); ++i)
        if (!list[i].closed && list[i].due <= w.now) closeInquiry(list[i]);
    // Confidence of the government in the ministry follows what it hears about the city, slowly.
    double mean = 0;
    for (const auto& d : w.districts) mean += d.confidence / static_cast<double>(w.districts.size());
    w.society.cabinet = lerp(w.society.cabinet, clamp01(0.2 + 0.8 * mean), 0.01);
}

void Simulation::closeInquiry(Inquiry& q) {
    Society& s = w.society;
    Rng& r = s.rng;
    Agency& ag = at(w.agencies, q.agency);
    Person& p = at(w.people, q.officer);
    double weight = 0, claim = 0, spread = 0;
    bool film = false;
    for (const auto& a : q.accounts) weight += a.weight, claim += a.weight * a.claim, film |= a.source == Source::Recording;
    claim /= std::max(0.01, weight);
    for (const auto& a : q.accounts) spread += a.weight * (a.claim - claim) * (a.claim - claim);
    spread = std::sqrt(spread / std::max(0.01, weight));
    q.conflict = spread;
    // Those who examine their own colleagues in a poor culture see less.
    const double seen = claim - (q.independent ? 0 : 0.4 * std::max(0.0, 0.7 - ag.culture)) + r.normal(0, 0.05);
    const bool settled = film || spread < 0.27;
    const Nature before = q.finding;
    q.finding = !settled && seen > 0.27 && seen < 0.75 ? Nature::Unresolved
                : seen < 0.33                          ? Nature::NoFault
                : seen < 0.58                          ? Nature::Mistake
                : seen < 0.8                           ? Nature::Negligence
                                                       : Nature::Deliberate;
    q.closed = w.now;
    ++s.stats.reviewed;
    Civilian& c = at(w.civilians, q.civilian);
    District& d = at(w.districts, q.district);
    if (faulty(q.finding)) {
        ++s.stats.upheld;
        if (minds()) {
            // Discipline follows what was found, not what was true.
            if (q.conduct == kNone) q.conduct = lapse(q.officer, ConductKind::UnfoundedComplaint, 0.4, q.incident);
            Conduct found = at(w.conduct, q.conduct);
            if (!found.known) {
                found.known = found.upheld = true;
                found.closed = w.now;
                const ConductKind truth = found.kind;
                found.kind = kindOf(q.finding);
                discipline(found, 0);
                found.kind = truth;
                q.sanction = found.sanction;
                at(w.conduct, q.conduct) = found;
            }
        }
        c.trust = clamp01(c.trust + 0.1); // somebody listened
        if (grave(q.finding)) {
            ++s.stats.faulted;
            const double cost = q.finding == Nature::Deliberate ? 1 : 0.5;
            d.confidence = clamp01(d.confidence - 0.01 * cost * (0.5 + q.harm));
            ag.reputation = clamp01(ag.reputation - 0.015 * cost);
            s.cabinet = clamp01(s.cabinet - 0.015 * cost * (0.5 + q.harm));
            est::Establishment(*this).sustained(q.agency, 0.5 + 0.5 * cost);
        }
    } else {
        s.stats.unresolved += q.finding == Nature::Unresolved;
        if (q.complaint) {
            c.trust = clamp01(c.trust - 0.1);
            d.confidence = clamp01(d.confidence - 0.001);
        }
        if (minds()) {
            if (faulty(q.truth) && grave(q.truth)) // it went well for them, and they know it
                mind(q.officer).deterrence = clamp01(mind(q.officer).deterrence - 0.05);
            else
                remember(q.officer, MemoryKind::Cleared, 0.3, 0.3);
        }
    }
    for (auto& x : s.decisions)
        if (x.contact == q.contact && x.officer == q.officer && x.review) x.finding = nameOf(kNatureLabels, q.finding);
    log(LogCategory::Accountability, grave(q.finding) ? 1 : 0,
        "Inquiry into " + std::string(nameOf(kAboutLabels, q.about)) + " by " + p.name + " (" + ag.shortName +
            "): " + nameOf(kNatureLabels, q.finding) + ".",
        q.agency, q.incident);

    if (q.independent && q.reopened && !faulty(before) && grave(q.finding)) { // the service had cleared its own member
        ++s.stats.overturned;
        s.cabinet = clamp01(s.cabinet - 0.02);
        ag.reputation = clamp01(ag.reputation - 0.02);
    }
    if (grave(q.finding)) leadershipAnswers(ag);
    // Somebody who is not satisfied may turn to the commission, once.
    const double again = q.complaint && !faulty(q.finding) && !q.independent
                             ? (0.25 + 0.4 * q.harm + 0.2 * soul(q.civilian).civic) * w.oversight.funding
                             : 0;
    if (r.chance(again)) {
        q.independent = q.reopened = true;
        q.closed = 0;
        const double looks = kWrong[idx(q.truth)] + r.normal(0, 0.12);
        q.accounts.push_back({Source::Expert, kNone, clamp01(looks), 0.8});
        for (auto& a : q.accounts) // questioned by outsiders, under oath, colleagues say a little more
            if (a.source == Source::Colleague) a.claim = lerp(a.claim, kWrong[idx(q.truth)], 0.35);
        q.due = w.now + static_cast<SimTime>(r.range(12, 24) * (1.5 - w.oversight.funding) * kDay);
    }
}

/// Repeated grave findings are the leadership's own affair: the commission reviews the agency, and its chief has to respond.
void Simulation::leadershipAnswers(Agency& ag) {
    int recent = 0;
    for (const auto& q : w.society.inquiries)
        if (q.agency == ag.id && q.closed && w.now - q.closed < kMemoryOfFaults)
            recent += grave(q.finding) + (q.reopened && grave(q.finding));
    for (const auto& b : w.law.breaches) recent += b.agency == ag.id && b.found && w.now - b.found < kMemoryOfFaults;
    if (recent < lawful("leadership_findings", 3) || !est::Establishment(*this).reviewLeadership(ag, 90 * kDay)) return;
    ++w.society.stats.leadership;
    const Id chief = ag.positions[0].holder;
    const double integrity = chief == kNone ? 0.4 : at(w.officials, chief).integrity;
    // A chief of integrity uses it to change things, another one closes ranks.
    ag.culture = clamp01(ag.culture + 0.06 * (integrity - 0.45));
    recommend(ag, Policy::Transparency, "repeated findings of misconduct");
    w.society.cabinet = clamp01(w.society.cabinet - 0.02);
    log(LogCategory::Leadership, 2,
        "The leadership of the " + ag.shortName + " has to answer for " + std::to_string(recent) +
            " grave findings about its members within four months.",
        ag.id);
}

} // namespace metro
