// SPDX-License-Identifier: Apache-2.0
// Independent oversight, standing agreements on jurisdiction, and joint operations between agencies.
#include "World/Simulation.h"

#include <algorithm>

namespace metro {

namespace {
constexpr SimTime kAnswerWithin = 14 * kDay, kDirectorWithin = 30 * kDay;
constexpr SimTime kProtocolLasts = 360 * kDay;
constexpr double kOversightShare = 0.02; ///< of the security envelope, at full funding
} // namespace

void Simulation::recommend(Agency& ag, Policy policy, const std::string& why) {
    for (const auto& r : w.oversight.recommendations)
        if (r.agency == ag.id && r.policy == policy &&
            (r.status <= AdviceStatus::Accepted || r.status == AdviceStatus::Rejected) && w.now - r.issued < 180 * kDay)
            return; // the same advice twice in half a year helps nobody
    Recommendation r;
    r.id = sizeOf(w.oversight.recommendations);
    r.agency = ag.id;
    r.policy = policy;
    r.level = std::min(1.0, std::max(0.7, ag.effective[idx(policy)] + 0.15));
    r.issued = w.now;
    r.text = why;
    w.oversight.recommendations.push_back(r);
    log(LogCategory::Accountability, 1,
        "The " + w.scenario.oversightName + " advises the " + ag.shortName + " to raise " + kPolicyNames[idx(policy)] + ": " +
            why + ".",
        ag.id);
}

void Simulation::oversightMonth() {
    Oversight& o = w.oversight;
    for (auto& ag : w.agencies) { // every agency pays its part; none of them decides how it is used
        const double cost = w.securityEnvelope * ag.budgetShare / 12 * kOversightShare * o.funding;
        ag.balance -= cost;
        ag.spentOversight += cost;
        o.spent += cost;
    }
    // Agencies are audited in turn. Full funding covers half of them each month.
    Rng& r = rng(Stream::Operations);
    const double wanted = 0.5 * o.funding * static_cast<double>(w.agencies.size());
    int audits = static_cast<int>(wanted);
    audits += r.chance(wanted - audits);
    for (; audits > 0; --audits) {
        Agency& ag = at(w.agencies, o.nextAudit);
        o.nextAudit = (o.nextAudit + 1) % sizeOf(w.agencies);
        ++o.audits;
        ag.culture = clamp01(ag.culture + 0.003); // being looked at helps by itself
        double morale = 0, skill = 0;
        int members = 0, complaints = 0;
        for (const auto& p : w.people)
            if (p.agency == ag.id && p.status < PersonStatus::Retired)
                morale += p.morale, skill += p.skill, complaints += p.complaints, ++members;
        if (members) morale /= members, skill /= members;
        const struct {
            Policy policy;
            double gap;
            const char* why;
        } findings[] = {
            {Policy::StaffWelfare, 0.58 - morale, "members are worn down and leaving"},
            {Policy::TrainingInvestment, 0.55 - skill, "training does not keep up with the work"},
            {Policy::Transparency, 0.6 - ag.culture, "problems are not reported internally"},
            {Policy::ForceRestraint, 0.4 - effectOf(ag, Policy::ForceRestraint), "guidance on restraint is weak"},
            {Policy::CommunityEngagement, 0.5 - ag.reputation, "residents have lost touch with the service"},
            {Policy::RecruitmentStandards, 3.0 * complaints / std::max(1, members) - 0.5, "complaints point to poor selection"},
        };
        const auto worst = std::max_element(std::begin(findings), std::end(findings),
                                            [](const auto& a, const auto& b) { return a.gap < b.gap; });
        if (worst->gap > 0) recommend(ag, worst->policy, worst->why);
    }
}

void Simulation::oversightDay() {
    // An index loop: settling one recommendation never adds another, but it writes to the log and to the agencies.
    for (size_t i = 0; i < w.oversight.recommendations.size(); ++i) {
        Recommendation& r = w.oversight.recommendations[i];
        const Agency& ag = at(w.agencies, r.agency);
        if (r.status == AdviceStatus::Open && w.now - r.issued >= kAnswerWithin) {
            const Official* o = chief(ag);
            const double will = o ? 0.5 * o->integrity + 0.2 * o->traits[3] + 0.3 * effectOf(ag, Policy::Transparency) : 0.4;
            const bool accepts = rng(Stream::Operations).chance(clamp01(1.6 * will - 0.25));
            settleRecommendation(r, accepts ? AdviceStatus::Accepted : AdviceStatus::Rejected);
        } else if (r.status == AdviceStatus::Rejected && w.now - r.issued >= kAnswerWithin + kDirectorWithin) {
            settleRecommendation(r, AdviceStatus::Dropped);
        }
    }
}

void Simulation::settleRecommendation(Recommendation& r, AdviceStatus answer) {
    Agency& ag = at(w.agencies, r.agency);
    const auto confidence = [&](double change) {
        for (auto& d : w.districts) d.confidence = sway(d.confidence, change / static_cast<double>(w.agencies.size()) * 3);
    };
    r.status = answer;
    std::string text;
    switch (answer) {
    case AdviceStatus::Accepted:
    case AdviceStatus::Ordered:
        ag.effective[idx(r.policy)] = lerp(ag.effective[idx(r.policy)], r.level, 0.5);
        ag.culture = clamp01(ag.culture + 0.01);
        confidence(0.003);
        if (Official* o = chief(ag)) {
            if (answer == AdviceStatus::Accepted) {
                o->preferences[idx(r.policy)] = lerp(o->preferences[idx(r.policy)], r.level, 0.5);
            } else {
                o->directorTrust = clamp01(o->directorTrust - 0.06);
                remember(*o, "overruled", -0.4, 0.6);
            }
        }
        if (answer == AdviceStatus::Ordered) ag.directive[idx(r.policy)] = std::max(ag.directive[idx(r.policy)], r.level);
        text = answer == AdviceStatus::Accepted ? " accepts the oversight advice on "
                                                : " is ordered to follow the oversight advice on ";
        break;
    case AdviceStatus::Rejected:
        confidence(-0.002);
        text = " rejects the oversight advice on ";
        break;
    default:
        confidence(-0.003);
        text = " will not follow the oversight advice on ";
        break;
    }
    log(LogCategory::Accountability, 1, "The " + ag.shortName + text + kPolicyNames[idx(r.policy)] + ".", ag.id);
}

void Simulation::setProtocol(Id lead, Id other, Id type, const std::string& by) {
    for (auto& p : w.protocols) // a new ruling replaces the old one
        if (p.type == type && ((p.lead == lead && p.other == other) || (p.lead == other && p.other == lead)) && p.until > w.now)
            p.until = w.now;
    w.protocols.push_back({lead, other, type, w.now, w.now + kProtocolLasts, 0});
    log(LogCategory::Accountability, 1,
        "Protocol " + by + ": the " + at(w.agencies, lead).shortName + " leads and the " + at(w.agencies, other).shortName +
            " assists at every " + at(w.scenario.incidentTypes, type).label + " that both claim.",
        lead);
}

void Simulation::jointOperationsDay() {
    for (auto& j : w.jointOperations) {
        if (j.complete || j.ends > w.now) continue;
        j.complete = true;
        const double x = clamp01(at(at(w.agencies, j.a).cooperation, j.b) + 0.06);
        at(at(w.agencies, j.a).cooperation, j.b) = at(at(w.agencies, j.b).cooperation, j.a) = x;
        for (Id a : {j.a, j.b}) at(w.agencies, a).reputation = clamp01(at(w.agencies, a).reputation + 0.01);
        log(LogCategory::Agency, 1,
            "The " + at(w.agencies, j.a).shortName + " and the " + at(w.agencies, j.b).shortName +
                " conclude their joint operation.",
            j.a);
    }
}

} // namespace metro
