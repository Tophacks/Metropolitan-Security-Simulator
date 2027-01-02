// SPDX-License-Identifier: Apache-2.0
// Commerce, public money and public confidence.
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

void Simulation::economyDay() {
    for (auto& d : w.districts) {
        d.commerceTrend = lerp(d.commerceTrend, d.commerce, 0.1);
        d.commerce = 0;
    }
}

void Simulation::economyMonth() {
    // The city's revenue follows confidence and the usable share of the road network; the security envelope follows revenue.
    double confidence = 0, open = 0, roads = 0;
    for (const auto& d : w.districts) confidence += d.confidence / static_cast<double>(w.districts.size());
    for (const auto& e : w.edges) {
        if (e.kind == RoadKind::Water) continue;
        roads += 1;
        open += e.closures == 0;
    }
    const double target =
        0.8 + 0.25 * confidence + 0.1 * (roads > 0 ? open / roads : 1) - 0.03 + rng(Stream::Economy).normal(0, 0.01);
    w.economyIndex = lerp(w.economyIndex, target, 0.15);

    for (auto& ag : w.agencies) {
        double income = w.securityEnvelope * ag.budgetShare / 12 * w.economyIndex;
        if (w.society.enabled) income *= 1 + 0.25 * (w.society.cabinet - 0.6); // what the government thinks of the ministry
        double payroll = 0;
        for (const auto& p : w.people)
            if (p.agency == ag.id && p.status < PersonStatus::Retired)
                payroll += w.scenario.tuning.monthlyWage *
                           (1 + 0.2 * p.rank + (p.official != kNone && !postOf(p) ? 0.25 : 0)); // senior staff without a post
        constexpr double allowance[] = {0.8, 0.5, 0.25, 0.25};                                  // for holding a post, by role
        for (const auto& p : ag.positions)
            if (p.holder != kNone) payroll += w.scenario.tuning.monthlyWage * allowance[idx(p.role)];
        ag.balance += income - payroll;
        ag.spentPayroll += payroll;
    }

    // Contractors hire when work is waiting and paid for, up to three times their normal size, and shrink again when it is not.
    int waiting = 0;
    for (const auto& d : w.damages) waiting += d.stage == RecoveryStage::Authorised;
    for (auto& c : w.contractors) {
        const bool funded = w.recoveryFunds > w.recoveryAnnual * 0.1;
        if (waiting > 0 && c.busy == c.crews && funded && c.crews < 3 * c.baseCrews)
            c.crews += std::max(1, c.baseCrews / 5);
        else if (c.busy < c.crews && c.crews > c.baseCrews)
            --c.crews;
    }

    // Planned resurfacing of the worst roads, as far as the money and the priority allow. It treats wear. A road with an open
    // damage record waits for its own repair, which this must not replace.
    std::vector<bool> broken(w.edges.size());
    for (const auto& d : w.damages)
        if (d.kind == TargetKind::Road && d.stage != RecoveryStage::Reopened) broken[static_cast<size_t>(d.target)] = true;
    int planned = static_cast<int>(1 + 10 * w.priorities[idx(Priority::InfrastructureResilience)]);
    std::vector<std::pair<double, Id>> worst;
    for (Id i = 0; i < sizeOf(w.edges); ++i)
        if (at(w.edges, i).kind != RoadKind::Water && at(w.edges, i).closures == 0 && !broken[static_cast<size_t>(i)] &&
            at(w.edges, i).condition < 0.75)
            worst.push_back({at(w.edges, i).condition, i});
    std::sort(worst.begin(), worst.end());
    for (const auto& [condition, i] : worst) {
        const double cost = 22000 * (1 - condition) * at(w.edges, i).length / 100;
        if (planned-- <= 0 || w.recoveryFunds < cost * 4) break;
        w.recoveryFunds -= cost;
        w.recoverySpent += cost;
        at(w.edges, i).condition = 0.95;
    }
}

void Simulation::confidenceDay() {
    // Residents judge the services they meet, so a large agency weighs more than a small one.
    double openness = 0, engagement = 0, reputation = 0, service = 0, members = 0;
    for (const auto& ag : w.agencies) members += ag.authorisedStrength;
    for (const auto& ag : w.agencies) {
        const double share = ag.authorisedStrength / members;
        service += share * commandMean(ag);
        openness += share * effectOf(ag, Policy::Transparency);
        engagement += share * effectOf(ag, Policy::CommunityEngagement);
        reputation += share * ag.reputation;
    }
    for (auto& d : w.districts) {
        double closed = 0, ruined = 0;
        for (Id e : d.edges) closed += at(w.edges, e).closures > 0;
        for (Id b : d.buildings) ruined += at(w.buildings, b).condition < 0.4;
        const double broken = std::min(1.0, 6 * closed / std::max<double>(1, static_cast<double>(d.edges.size())) +
                                                6 * ruined / std::max<double>(1, static_cast<double>(d.buildings.size())));
        const double target = 0.22 + 0.42 * reputation + 0.14 * openness + 0.16 * engagement - 0.25 * broken +
                              0.04 * (w.oversight.funding - 0.5) + 0.3 * (service - 0.6);
        d.confidence = clamp01(lerp(d.confidence, target, 0.02));
    }
    for (auto& ag : w.agencies) // standing drifts back toward what the organisation deserves
        ag.reputation = lerp(ag.reputation,
                             clamp01(0.3 + 0.5 * ag.culture + 0.5 * (commandMean(ag) - 0.6) -
                                     0.05 * std::min(1.0, ag.backlog / std::max(1.0, 1.5 * ag.authorisedStrength))),
                             0.012);
}

} // namespace metro
