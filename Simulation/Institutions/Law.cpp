// SPDX-License-Identifier: Apache-2.0
// The law in practice: who leads, who may help whom and for how long, whose case it is, and what happens when the services
// cannot cope any more. Leaders and officers decide for themselves whether they keep to it. A breach is recorded as a fact here
// and becomes known only when somebody looks.
#include "Establishment/Establishment.h"
#include "Institutions/Fleet.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr SimTime kAnswered = 15 * kMinute; ///< a call that nobody has taken after this time counts as unanswered
constexpr SimTime kMinisterHas = 2 * kHour; ///< before the vice-minister decides on an emergency
constexpr SimTime kAskAgain = kHour;        ///< after a refusal
constexpr SimTime kForgotten = 180 * kDay;  ///< breaches that nobody found by then stay unknown
bool lists(const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); }
bool covers(const SectionDef& s, const Agency& ag) {
    return (s.tiers.empty() && s.agencies.empty()) || lists(s.tiers, kAgencyTierNames[idx(ag.tier)]) || lists(s.agencies, ag.key);
}
} // namespace

const SectionDef* Simulation::section(std::string_view rule, const std::string& matter, const Agency* ag) const {
    for (const auto& act : w.scenario.legislation)
        for (const auto& s : act.sections)
            if (s.rule == rule && (matter.empty() || s.matters.empty() || lists(s.matters, matter)) && (!ag || covers(s, *ag)))
                return &s;
    return nullptr;
}

double Simulation::lawful(std::string_view rule, double otherwise) const {
    const SectionDef* s = section(rule);
    return s ? s->value : otherwise;
}

void Simulation::lawFound() {
    LawState& l = w.law;
    if (w.scenario.legislation.empty() || !w.society.enabled) return;
    l.enabled = true;
    l.rng.state = w.seed ^ 0x6c6567697331ull;
    l.strain.assign(w.agencies.size(), 0);
}

void Simulation::breach(std::string_view rule, Id agency, Id person, Id incident, std::string text) {
    const SectionDef* s = section(rule);
    if (!w.law.enabled || !s) return;
    Breach b;
    b.id = sizeOf(w.law.breaches);
    b.agency = agency, b.person = person, b.incident = incident;
    b.t = w.now;
    b.section = s->id;
    b.text = std::move(text);
    w.law.breaches.push_back(std::move(b));
}

void Simulation::breachFound(Breach& b) {
    if (b.found) return;
    b.found = w.now;
    Agency& ag = at(w.agencies, b.agency);
    ag.reputation = clamp01(ag.reputation - 0.008);
    w.society.cabinet = clamp01(w.society.cabinet - 0.006);
    est::Establishment(*this).sustained(b.agency, 0.4);
    log(LogCategory::Accountability, 1, "Found contrary to " + b.section + ": the " + ag.shortName + " " + b.text + ".", b.agency,
        b.incident);
    leadershipAnswers(ag);
}

// --- Assistance ---------------------------------------------------------------------------------------------------------------

bool Simulation::emergency() const { return !w.law.emergencies.empty() && !w.law.emergencies.back().ended; }

Plea* Simulation::agreementFor(const Incident& inc, Id helper) {
    for (size_t i = w.law.pleas.size(); i-- > 0;) {
        Plea& p = w.law.pleas[i];
        if (w.now - p.asked > 4 * kDay) break;
        if (p.kind == PleaKind::Assistance && p.state == PleaState::Granted && p.from == inc.lead && p.to == helper &&
            p.until > w.now && (p.incident == kNone || p.incident == inc.id))
            return &p;
    }
    return nullptr;
}

/// Whether the law lets a crew of another service work at this incident.
bool Simulation::mayAssist(const Incident& inc, const Agency& helper, Capability cap, bool claimant) {
    if (!at(w.agencies, inc.lead).can[idx(cap)]) return true; // work that only the other service can do
    if (emergency() || inc.reportedSeverity >= lawful("immediate_danger", 0)) return true;
    for (const auto& k : w.society.contacts) // an officer who believes that somebody is armed has asked for help
        if (k.incident == inc.id && k.asked && k.stage != ContactStage::Over) return true;
    if (claimant && section("concurrent", at(w.scenario.incidentTypes, inc.reportedType).key, &helper)) return true;
    for (const auto& p : w.protocols)
        if (p.type == inc.reportedType && p.until > w.now &&
            ((p.lead == inc.lead && p.other == helper.id) || (p.lead == helper.id && p.other == inc.lead)))
            return true;
    for (const auto& j : w.jointOperations)
        if (!j.complete && ((j.a == inc.lead && j.b == helper.id) || (j.b == inc.lead && j.a == helper.id))) return true;
    return agreementFor(inc, helper.id) != nullptr;
}

/// Share of a service's crews with this ability that are on duty and free; -1 when it has none.
double Simulation::freeShare(Id agency, Capability cap) const {
    int crews = 0, free = 0;
    for (const auto& u : w.units) {
        if (u.agency != agency || u.status == UnitStatus::OffDuty || u.ending || !provides(at(w.vehicles, u.vehicle).kind, cap))
            continue;
        ++crews;
        free += u.incident == kNone &&
                (u.status == UnitStatus::Station || u.status == UnitStatus::Patrolling || u.status == UnitStatus::Returning);
    }
    return crews ? static_cast<double>(free) / crews : -1;
}

/// Asks the services that could help, one after the other, until one agrees. Without an incident it is standing assistance.
bool Simulation::askAssistance(Id agency, const Incident* inc, Capability cap) {
    LawState& l = w.law;
    const Agency& lead = at(w.agencies, agency);
    struct Neighbour {
        Id id;
        double rank, free;
    };
    std::vector<Neighbour> all;
    for (const auto& ag : w.agencies) {
        if (ag.id == agency || !ag.can[idx(cap)] || (cap == Capability::Patrol && !section("arrest_powers", "", &ag))) continue;
        const double free = freeShare(ag.id, cap);
        if (inc ? free <= 0 : free < 0) continue; // standing help is for the hours to come, so the busy are asked as well
        bool asked = false;
        for (size_t i = l.pleas.size(); i-- > 0 && w.now - l.pleas[i].asked < kAskAgain;)
            asked |= l.pleas[i].kind == PleaKind::Assistance && l.pleas[i].from == agency && l.pleas[i].to == ag.id &&
                     l.pleas[i].incident == (inc ? inc->id : kNone);
        if (asked) continue;
        const double tier = ag.tier == AgencyTier::Provincial ? 0.6 : ag.tier == AgencyTier::Federal ? 0 : 0.2;
        all.push_back({ag.id, tier + at(lead.cooperation, ag.id), free});
    }
    std::stable_sort(all.begin(), all.end(), [](const Neighbour& a, const Neighbour& b) { return a.rank > b.rank; });
    if (all.size() > 2) all.resize(2);
    for (const auto& n : all) {
        Agency& ag = at(w.agencies, n.id);
        const double urgency = inc ? inc->reportedSeverity : at(l.strain, agency);
        const double helps = clamp01(0.2 + 0.5 * at(ag.cooperation, agency) + 0.4 * (effectOf(ag, Policy::MutualAid) - 0.5) +
                                     0.8 * (n.free - 0.5) + 0.4 * urgency);
        Plea p;
        p.id = sizeOf(l.pleas);
        p.from = agency, p.to = n.id;
        p.incident = inc ? inc->id : kNone;
        p.asked = p.decided = w.now;
        p.section = section("request_hours")->id;
        p.reason = inc ? "no crew of its own is free" : "its crews cannot keep up with the calls";
        const bool agreed = l.rng.chance(helps);
        p.state = agreed ? PleaState::Granted : PleaState::Refused;
        if (agreed) p.until = w.now + static_cast<SimTime>(lawful("request_hours", 12) * kHour);
        const double change = agreed ? 0.002 : -0.004;
        at(ag.cooperation, agency) = clamp01(at(ag.cooperation, agency) + change);
        at(at(w.agencies, agency).cooperation, n.id) = clamp01(at(lead.cooperation, n.id) + change);
        l.pleas.push_back(std::move(p));
        log(LogCategory::Agency, inc ? 0 : 1,
            "The " + ag.shortName + (agreed ? " agrees" : " declines") + " to help the " + lead.shortName +
                (inc ? " with a call in " + at(w.districts, inc->district).name : std::string(" with standing assistance")) + ".",
            agency, inc ? inc->id : kNone);
        if (agreed) return true;
    }
    return false;
}

void Simulation::lawHour() {
    LawState& l = w.law;
    if (!l.enabled) return;
    int unanswered = 0;
    std::vector<int> waiting(w.agencies.size(), 0);
    for (Id id : w.activeIncidents) {
        const Incident& inc = at(w.incidents, id);
        if (inc.status != IncidentStatus::Reported || !inc.units.empty() || inc.disputed || def(inc).needs.empty()) continue;
        waiting[static_cast<size_t>(inc.lead)] += w.now - inc.reported > 10 * kMinute;
        unanswered += w.now - inc.reported > kAnswered;
    }
    for (auto& p : l.pleas)
        if (p.state == PleaState::Granted && p.kind == PleaKind::Assistance &&
            (p.until <= w.now || (p.incident != kNone && at(w.incidents, p.incident).closed)))
            p.state = PleaState::Ended;
    for (auto& ag : w.agencies) {
        if (!ag.can[idx(Capability::Patrol)] || !section("leads", "", &ag)) continue;
        const double free = freeShare(ag.id, Capability::Patrol);
        const double load = clamp01(0.2 * at(waiting, ag.id) + (free < 0 ? 0 : 1.6 * std::max(0.0, 0.35 - free)));
        double& strain = at(l.strain, ag.id);
        strain = lerp(strain, load, 0.5);
        if (strain < lawful("request_strain", 1)) continue;
        bool standing = false;
        for (const auto& p : l.pleas)
            standing |= p.kind == PleaKind::Assistance && p.from == ag.id && p.incident == kNone && p.state == PleaState::Granted;
        // A chief who hates to ask, waits longer than is good for the city.
        const Official* o = chief(ag);
        if (!standing && l.rng.chance(0.3 + 0.4 * (o ? o->crisis : 0.4) + 0.3 * (effectOf(ag, Policy::MutualAid) - 0.3)))
            askAssistance(ag.id, nullptr, Capability::Patrol);
    }

    // Emergencies: an application, a decision by the government, an end that comes by itself, and a report afterwards.
    l.overwhelmed = unanswered >= lawful("emergency_calls", 1e9) ? l.overwhelmed + 1 : 0;
    if (emergency()) {
        Emergency& e = l.emergencies.back();
        const bool calm = *std::max_element(l.strain.begin(), l.strain.end()) < 0.15 && w.now - e.since > 12 * kHour;
        if (w.now < e.until && !calm) return;
        e.ended = true, e.until = w.now;
        at(l.pleas, e.plea).state = PleaState::Ended;
        log(LogCategory::System, 2,
            calm ? "The state of emergency is lifted: the services cope again."
                 : "The state of emergency expires as the law provides.");
        return;
    }
    Plea* open = nullptr;
    for (auto& p : l.pleas)
        if (p.kind == PleaKind::Emergency && p.state == PleaState::Asked) open = &p;
    if (open) {
        const Request& r = at(w.requests, open->letter);
        if (r.open && w.now - open->asked >= kMinisterHas) // the Director is not at the desk
            resolveRequest(at(w.requests, open->letter), unanswered >= 0.7 * lawful("emergency_calls", 1), "the vice-minister");
        return;
    }
    if (l.overwhelmed < lawful("emergency_hours", 1e9)) return;
    for (const auto& p : l.pleas)
        if (p.kind == PleaKind::Emergency && w.now - p.asked < 12 * kHour) return;
    const Id asks = static_cast<Id>(std::max_element(waiting.begin(), waiting.end()) - waiting.begin());
    Request r;
    r.id = sizeOf(w.requests);
    r.agency = asks;
    r.kind = RequestKind::Emergency;
    r.created = w.now;
    r.text = "a declaration of emergency: " + std::to_string(unanswered) + " calls have nobody";
    Plea p;
    p.id = sizeOf(l.pleas);
    p.kind = PleaKind::Emergency;
    p.from = asks;
    p.letter = r.id;
    p.asked = w.now;
    p.crews = unanswered;
    p.section = section("emergency_calls")->id;
    p.reason = r.text;
    w.requests.push_back(std::move(r));
    l.pleas.push_back(std::move(p));
    log(LogCategory::System, 2, "The " + at(w.agencies, asks).shortName + " applies for " + l.pleas.back().reason + ".", asks);
}

void Simulation::emergencyDecided(const Request& r, bool approve, const std::string& by) {
    LawState& l = w.law;
    for (auto& p : l.pleas) {
        if (p.kind != PleaKind::Emergency || p.letter != r.id) continue;
        p.state = approve ? PleaState::Granted : PleaState::Refused;
        p.decided = w.now;
        if (!approve) return;
        Emergency e;
        e.plea = p.id;
        e.since = w.now;
        e.until = p.until = w.now + static_cast<SimTime>(lawful("emergency_days", 3) * kDay);
        e.calls = p.crews;
        e.by = by;
        p.crews = 0;
        l.emergencies.push_back(e);
        log(LogCategory::System, 2,
            "A state of emergency is declared by " + by + ". It ends after " +
                std::to_string(std::lround(lawful("emergency_days", 3))) + " days at the latest.");
    }
}

void Simulation::lawDay() {
    LawState& l = w.law;
    if (!l.enabled) return;
    for (auto& b : l.breaches) {
        if (b.found || w.now - b.t > kForgotten) continue;
        const double open = effectOf(at(w.agencies, b.agency), Policy::Transparency);
        if (l.rng.chance(0.01 + 0.03 * w.oversight.funding + 0.02 * open)) breachFound(b);
    }
    for (auto& e : l.emergencies) {
        if (!e.ended || e.reviewed || w.now - e.until < static_cast<SimTime>(lawful("emergency_review_days", 10) * kDay))
            continue;
        e.reviewed = w.now;
        // The commission reads the logs of the control rooms. Help that nobody used speaks against the declaration.
        const double grounds = e.calls / std::max(1.0, lawful("emergency_calls", 1)) + 0.1 * std::min(5, e.crews);
        e.justified = grounds + l.rng.normal(0, 0.12) > 1.1;
        w.society.cabinet = clamp01(w.society.cabinet + (e.justified ? 0.02 : -0.04));
        log(LogCategory::Accountability, 2,
            "The " + w.scenario.oversightName + " reports that the declaration of emergency was " +
                (e.justified ? "justified." : "not justified by the conditions."));
    }
}

// --- Whose case it is ---------------------------------------------------------------------------------------------------------

/// The investigators work out what kind of matter they have, and whether it is theirs.
void Simulation::caseHolder(Investigation& v, Case& f, const Offence& o) {
    LawState& l = w.law;
    if (!l.enabled || v.agency == kNone) return;
    Rng& r = l.rng;
    const std::string kind = kOffenceNames[idx(o.kind)];
    const bool federal = section("federal_offence", kind) != nullptr;
    const auto holds = [&](Id a) { return section("federal_offence", "", &at(w.agencies, a)) != nullptr; };
    const auto plea = [&](PleaKind k, Id to, PleaState state, const char* rule, const char* why) {
        Plea p;
        p.id = sizeOf(l.pleas);
        p.kind = k, p.state = state;
        p.from = v.agency, p.to = to;
        p.incident = v.incident, p.file = f.id;
        p.asked = p.decided = w.now;
        p.section = section(rule)->id;
        p.reason = why;
        l.pleas.push_back(std::move(p));
    };
    const auto load = [&](Id a) {
        int open = 0, people = 0;
        for (const auto& x : w.investigations) open += x.open && x.agency == a;
        for (const auto& p : w.people)
            people += p.agency == a && p.branch == Branch::Investigation && p.status == PersonStatus::Active;
        return static_cast<double>(open) / std::max(1, people);
    };
    const auto handOver = [&](Id to) {
        v.agency = f.agency = to;
        f.partner = kNone;
        assignInvestigator(v);
    };
    if (!f.known) { // what the traces, the papers or an assessment say about the nature of it
        int clues = 0;
        for (const auto& c : f.clues) clues += c.kind != ClueKind::Witness && c.kind != ClueKind::Tip;
        const double u = r.uniform();
        if (federal ? u < 0.12 + 0.2 * std::min(3, clues) : o.network != kNone && u < 0.02) f.known = true;
        if (!f.known) goto joint;
        if (holds(v.agency)) return;
        Id to = kNone;
        double best = 1e9;
        for (const auto& ag : w.agencies)
            if (ag.can[idx(Capability::Investigation)] && holds(ag.id))
                if (const double x = load(ag.id) - 2 * at(ag.cooperation, v.agency); x < best) best = x, to = ag.id;
        if (to == kNone) return;
        Agency &mine = at(w.agencies, v.agency), &other = at(w.agencies, to);
        if (!federal) { // a serious case that looked bigger than it was
            plea(PleaKind::Transfer, to, PleaState::Refused, "federal_offence", "it is not a federal offence");
            log(LogCategory::Agency, 0,
                "The " + other.shortName + " returns a case to the " + mine.shortName + ": it is not a federal offence.", to,
                v.incident);
            return;
        }
        // Some would rather keep a promising case, and few find out.
        const Official* o_ = chief(mine);
        const double keeps = 0.6 * (1 - at(mine.cooperation, to)) * (1.2 - (o_ ? o_->integrity : 0.6));
        if (r.chance(keeps)) {
            f.withheld = true;
            breach("federal_offence", mine.id, v.investigator, v.incident,
                   "kept a federal matter to itself instead of handing it over");
            return;
        }
        const bool busy = load(to) > 5 && r.chance(0.6);
        plea(busy ? PleaKind::Joint : PleaKind::Transfer, to, PleaState::Granted, "federal_offence",
             busy ? "a federal offence, but the federal service has nobody free to take it over" : "a federal offence");
        log(LogCategory::Agency, 1,
            "The " + mine.shortName + (busy ? " and the " : " hands a case to the ") + other.shortName +
                (busy ? " investigate a federal offence together." : ": a federal offence."),
            to, v.incident);
        if (busy)
            f.partner = to;
        else
            handOver(to);
        return;
    }
    if (f.withheld && r.chance(0.08)) { // the federal service hears of it from its own sources
        Id rival = kNone;
        for (const auto& a : w.society.assessments)
            if (a.network != kNone && a.network == o.network && holds(a.agency) &&
                at(w.agencies, a.agency).can[idx(Capability::Investigation)])
                rival = a.agency;
        if (rival == kNone) return;
        Agency &mine = at(w.agencies, v.agency), &other = at(w.agencies, rival);
        ++mine.stats.disputes, ++other.stats.disputes;
        at(mine.cooperation, rival) = clamp01(at(mine.cooperation, rival) - 0.04);
        at(other.cooperation, mine.id) = clamp01(at(other.cooperation, mine.id) - 0.04);
        for (auto& b : l.breaches)
            if (b.incident == v.incident && b.agency == mine.id) breachFound(b);
        plea(PleaKind::Transfer, rival, PleaState::Granted, "federal_offence", "claimed by the federal service");
        log(LogCategory::Agency, 1, "The " + other.shortName + " claims a case that the " + mine.shortName + " had kept.", rival,
            v.incident);
        f.withheld = false;
        handOver(rival);
        return;
    }
joint:
    if (f.partner != kNone || f.asked || v.progress < 0.4 * v.effort || o.severity < lawful("joint_severity", 1e9) ||
        f.next > w.now)
        return;
    // A serious case that does not move. Whoever holds it may ask for more hands.
    f.asked = true;
    const Agency& mine = at(w.agencies, v.agency);
    Id to = kNone;
    double best = 0;
    for (const auto& ag : w.agencies)
        if (ag.id != mine.id && ag.can[idx(Capability::Investigation)])
            if (const double x = at(mine.cooperation, ag.id) + (ag.tier == AgencyTier::Provincial ? 0.4 : 0); x > best)
                best = x, to = ag.id;
    const double pride = r.uniform();
    if (to == kNone || pride > 0.35 + at(mine.cooperation, to)) return;
    const Agency& other = at(w.agencies, to);
    const bool agrees = r.chance(clamp01(0.3 + 0.7 * at(other.cooperation, mine.id) - 0.08 * load(to)));
    plea(PleaKind::Joint, to, agrees ? PleaState::Granted : PleaState::Refused, "joint_severity",
         agrees ? "a serious case that needs more people" : "the other service has no investigators to spare");
    if (agrees) f.partner = to;
    log(LogCategory::Agency, 0,
        "The " + other.shortName + (agrees ? " joins" : " declines to join") + " an investigation of the " + mine.shortName + ".",
        mine.id, v.incident);
}

/// Whether the holder of a case, or its partner, has been told what a service believes about a group.
bool Simulation::sharedWith(const Assessment& a, const Case& f) const {
    return !w.law.enabled || a.agency == f.agency || (f.partner != kNone && a.agency == f.partner) ||
           std::count(a.shared.begin(), a.shared.end(), f.agency);
}

/// Investigators who believe that a group exists look into it, and may come across things that nobody ever reported.
void Simulation::ownEnquiries() {
    if (!w.law.enabled) return;
    const size_t known = w.society.assessments.size();
    for (size_t i = 0; i < known; ++i) {
        const Assessment a = w.society.assessments[i];
        const Agency& ag = at(w.agencies, a.agency);
        if (a.confidence < 0.5 || !ag.can[idx(Capability::Investigation)]) continue;
        const double luck = w.law.rng.uniform();
        if (a.network == kNone || luck > 0.12 * a.confidence * (0.4 + effectOf(ag, Policy::InvestigationFocus))) continue;
        const bool federal = section("federal_offence", "", &ag) != nullptr;
        for (Id o = sizeOf(w.society.offences) - 1; o >= 0; --o) {
            const Offence& x = at(w.society.offences, o);
            if (w.now - x.t > 60 * kDay) break;
            if (x.network != a.network || x.incident != kNone || x.stage != OffenceStage::Done) continue;
            // A federal service leaves local matters to the local police.
            if (federal && !section("federal_offence", kOffenceNames[idx(x.kind)])) continue;
            offenceKnown(o, a.agency);
            const Id incident = at(w.society.offences, o).incident;
            if (incident == kNone || caseOf(incident) != kNone) break;
            openInvestigation(at(w.incidents, incident));
            Investigation& v = w.investigations.back();
            v.agency = a.agency;
            assignInvestigator(v);
            if (const Id f = caseOf(incident); f != kNone) {
                at(w.society.cases, f).agency = a.agency;
                at(w.society.cases, f)
                    .clues.push_back(
                        {ClueKind::Intelligence, at(w.society.offences, o).offender, 0.15 + 0.3 * a.confidence, w.now});
            }
            log(LogCategory::Agency, 1, "The " + ag.shortName + " opens a case that nobody had reported.", a.agency, incident);
            break;
        }
    }
}

/// The services tell each other what they believe, when the law lets them and they want to.
void Simulation::shareAssessments() {
    if (!w.law.enabled) return;
    const double least = lawful("share_intelligence", 2);
    for (auto& a : w.society.assessments) {
        if (a.confidence < least) continue;
        const Agency& mine = at(w.agencies, a.agency);
        for (const auto& ag : w.agencies) {
            if (ag.id == a.agency || !ag.can[idx(Capability::Investigation)] ||
                std::count(a.shared.begin(), a.shared.end(), ag.id))
                continue;
            if (w.law.rng.chance(0.12 * at(mine.cooperation, ag.id) * a.confidence)) a.shared.push_back(ag.id);
        }
    }
}

} // namespace metro
