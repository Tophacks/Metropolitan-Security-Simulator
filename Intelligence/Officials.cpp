// SPDX-License-Identifier: Apache-2.0
// Senior officials: attributes, memory, mood, relationships, and the monthly utility-based decision of each agency chief.
#include "Intelligence/Cognition.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
enum Trait { Openness, Conscientiousness, Extraversion, Agreeableness, Neuroticism };
constexpr size_t kMemories = 12;

std::string percent(double v) { return std::to_string(static_cast<int>(std::lround(v * 100))) + "%"; }
} // namespace

void Simulation::createOfficials() {
    Rng& r = rng(Stream::Intelligence);
    for (size_t a = 0; a < w.agencies.size(); ++a) {
        // The most senior people form the leadership pool: every post filled, and three further candidates.
        std::vector<Id> pool;
        for (const auto& p : w.people)
            if (p.agency == static_cast<Id>(a)) pool.push_back(p.id);
        std::stable_sort(pool.begin(), pool.end(), [&](Id x, Id y) {
            const Person &p = at(w.people, x), &q = at(w.people, y);
            return p.rank * 10 + p.experience > q.rank * 10 + q.experience;
        });
        const size_t posts = w.agencies[a].positions.size();
        const size_t wanted = std::min<size_t>(w.scenario.agencies[a].strength >= 20 ? posts + 3 : posts, pool.size());
        for (size_t i = 0; i < wanted; ++i) {
            const Id o = createOfficial(w.agencies[a], pool[i]);
            if (i < w.agencies[a].positions.size()) appoint(w.agencies[a], static_cast<int>(i), o, false);
        }
    }
    // Existing professional relationships between chiefs shape cooperation from the first day.
    for (auto& x : w.agencies)
        for (auto& y : w.agencies) {
            if (y.id <= x.id) continue;
            Official *p = chief(x), *q = chief(y);
            if (!p || !q) continue;
            const double similarity =
                1 - std::abs(p->traits[Openness] - q->traits[Openness]) - std::abs(p->integrity - q->integrity);
            const double trust = std::clamp(r.normal(0.25 * similarity, 0.25), -1.0, 1.0);
            p->relations.push_back({q->id, trust});
            q->relations.push_back({p->id, trust});
            at(x.cooperation, y.id) = at(y.cooperation, x.id) = clamp01(0.5 + 0.3 * trust);
        }
}

Id Simulation::createOfficial(Agency& ag, Id person) {
    Rng& r = rng(Stream::Intelligence);
    Person& p = at(w.people, person);
    Official o;
    o.id = sizeOf(w.officials);
    o.person = person;
    o.agency = ag.id;
    o.name = p.name;
    o.experience = p.experience;
    o.integrity = p.integrity;
    o.leadership = clamp01(r.normal(0.4 + 0.012 * p.experience, 0.13));
    o.crisis = clamp01(r.normal(0.4 + 0.01 * p.experience, 0.15));
    o.communication = clamp01(r.normal(0.55, 0.16));
    o.loyalty = clamp01(r.normal(0.55, 0.17));
    for (double& t : o.traits) t = clamp01(r.normal(0.5, 0.17));
    for (size_t i = 0; i < o.preferences.size(); ++i)
        o.preferences[i] = clamp01(r.normal(at(ag.directive, static_cast<Id>(i)), 0.2));
    // Personality colours policy taste.
    auto lean = [&](Policy k, double v) { o.preferences[idx(k)] = clamp01(o.preferences[idx(k)] + v); };
    lean(Policy::CommunityEngagement, 0.3 * (o.traits[Agreeableness] - 0.5));
    lean(Policy::Transparency, 0.4 * (o.integrity - 0.75));
    lean(Policy::Preparedness, 0.3 * (o.traits[Conscientiousness] - 0.5));
    lean(Policy::MutualAid, 0.3 * (o.traits[Agreeableness] - 0.5));
    o.career.push_back("Joined the " + ag.shortName + " " + std::to_string(static_cast<int>(p.experience)) +
                       " years before the current administration");
    p.official = o.id;
    w.officials.push_back(std::move(o));
    return p.official;
}

const Official* Simulation::chief(const Agency& ag) const {
    const Id h = ag.positions.empty() ? kNone : ag.positions[0].holder;
    return h == kNone ? nullptr : &at(w.officials, h);
}
Official* Simulation::chief(const Agency& ag) { return const_cast<Official*>(static_cast<const Simulation*>(this)->chief(ag)); }

void Simulation::appoint(Agency& ag, int position, Id official, bool acting) {
    Official& o = at(w.officials, official);
    for (auto& other : w.agencies) // an official holds one post at a time
        for (auto& p : other.positions)
            if (p.holder == official) p.holder = kNone, p.acting = false, p.since = w.now;
    Position& p = at(ag.positions, position);
    if (p.holder != kNone && p.holder != official) vacate(ag, position, "replaced");
    p.holder = official;
    p.acting = acting;
    p.since = w.now;
    if (w.now == 0) {
        p.since = -180 * kDay; // the first leaders know their posts
        o.career.push_back(p.title + ", " + ag.shortName);
        return;
    }
    o.career.push_back("Day " + std::to_string(w.now / kDay) + ": " + (acting ? "acting " : "") + p.title + ", " + ag.shortName);
    if (o.agency != ag.id) {
        // An outsider brings ideas but unsettles the ranks.
        for (auto& q : w.people)
            if (q.agency == ag.id && q.rank >= 2) q.morale = clamp01(q.morale - 0.05);
        Person& self = at(w.people, o.person);
        leaveCrew(self.id);
        self.agency = ag.id;
        self.leaveUntil = 0;
        o.agency = ag.id;
    }
    if (Person& self = at(w.people, o.person); p.role >= PostRole::DivisionCommander) {
        int b = 0;
        while (!(p.branches >> b & 1)) ++b;
        self.branch = static_cast<Branch>(b);
        if (p.district != kNone) self.district = p.district;
    }
    remember(o, "appointed", 0.6, 0.9);
    if (!acting && position == 0) o.directorTrust = clamp01(o.directorTrust + 0.15); // the Director's own choice
    log(LogCategory::Leadership, acting ? 0 : 2,
        o.name + (acting ? " becomes acting " : " is appointed ") + p.title + " of the " + ag.shortName + ".", ag.id);
}

void Simulation::vacate(Agency& ag, int position, const std::string& why) {
    Position& p = at(ag.positions, position);
    if (p.holder == kNone) return;
    Official& o = at(w.officials, p.holder);
    o.career.push_back("Day " + std::to_string(w.now / kDay) + ": left as " + p.title + ", " + ag.shortName + " (" + why + ")");
    remember(o, "left_office", -0.7, 0.9);
    if (position == 0) o.directorTrust = clamp01(o.directorTrust - 0.25);
    // The ranks take a side: losing a respected leader hurts, losing a poor one is a relief.
    if (p.role <= PostRole::Deputy) {
        const double respect = leadershipOf(p, Branch::Patrol) - 0.5;
        for (auto& q : w.people)
            if (q.agency == ag.id && q.status < PersonStatus::Retired)
                q.morale = clamp01(q.morale - (p.role == PostRole::Chief ? 0.12 : 0.05) * respect);
    }
    p.holder = kNone;
    p.acting = false;
    p.since = w.now;
    log(LogCategory::Leadership, 2, o.name + " leaves the post of " + p.title + ", " + ag.shortName + " (" + why + ").", ag.id);
}

void Simulation::remember(Official& o, const std::string& kind, double valence, double salience) {
    // Neurotic characters feel bad news more strongly; conscientious ones dampen it.
    if (valence < 0) valence *= 0.7 + 0.8 * o.traits[Neuroticism] - 0.3 * o.traits[Conscientiousness];
    o.memories.push_back({w.now, kind, valence, clamp01(salience)});
    if (o.memories.size() > kMemories) {
        // Forget the least salient memory, with older ones fading first.
        const auto strength = [&](const Memory& m) {
            return m.salience * (1.0 / (1.0 + static_cast<double>(w.now - m.t) / (60.0 * kDay)));
        };
        o.memories.erase(std::min_element(o.memories.begin(), o.memories.end(),
                                          [&](const Memory& a, const Memory& b) { return strength(a) < strength(b); }));
    }
    o.mood = std::clamp(o.mood + 0.4 * valence * salience, -1.0, 1.0);
    if (valence < 0) o.stress = clamp01(o.stress - 0.15 * valence * salience);
}

namespace {
/// How suitable a candidate looks to a chief. An able, honest chief judges on merit; a weak one prefers people who are loyal and
/// liked. Without a chooser, merit alone decides.
double suitability(const Official& o, const Official* chooser) {
    const double merit = (o.leadership + 0.5 * o.integrity + 0.02 * std::min(o.experience, 25.0)) / 2;
    if (!chooser) return merit;
    double trust = 0;
    for (const auto& r : chooser->relations)
        if (r.other == o.id) trust = r.trust;
    const double favour = 0.6 * o.loyalty + 0.4 * (trust + 1) / 2;
    return lerp(favour, merit, clamp01(0.6 * chooser->leadership + 0.4 * chooser->integrity));
}
} // namespace

/// The internal candidate for a post, or kNone. Holders of higher or equal posts are not considered.
Id Simulation::chooseCommander(const Agency& ag, int position, const Official* chooser) const {
    const Position& p = at(ag.positions, position);
    Id best = kNone;
    double score = 0;
    for (const auto& o : w.officials) {
        if (!o.available || o.agency != ag.id) continue;
        bool dismissed = false, busy = false;
        for (const auto& m : o.memories) dismissed |= m.kind == "left_office";
        for (const auto& other : ag.positions) busy |= &other != &p && other.holder == o.id && other.role <= p.role;
        if (busy) continue;
        const double s = suitability(o, chooser) - (dismissed ? 5 : 0);
        if (best == kNone || s > score) score = s, best = o.id;
    }
    return best;
}

/// The Director appoints the chief and the chief everybody below. Until there is a confirmed chief, vacancies are covered by
/// acting leaders.
void Simulation::fillPosts(Agency& ag) {
    for (int k = 0; k < sizeOf(ag.positions); ++k) {
        const Official* boss = k > 0 && !ag.positions[0].acting ? chief(ag) : nullptr;
        Position& p = at(ag.positions, k);
        const bool vacant = p.holder == kNone && w.now - p.since >= 3 * kDay;
        const bool unsettled = boss && p.acting && w.now - ag.positions[0].since >= 14 * kDay;
        if (!vacant && !unsettled) continue;
        Id best = chooseCommander(ag, k, boss);
        if (best == kNone) { // grow a new senior official from the ranks
            Id senior = kNone;
            for (const auto& q : w.people)
                if (q.agency == ag.id && q.status == PersonStatus::Active && q.official == kNone && q.unit == kNone &&
                    (senior == kNone ||
                     q.rank * 10 + q.experience > at(w.people, senior).rank * 10 + at(w.people, senior).experience))
                    senior = q.id;
            if (senior == kNone) continue;
            best = createOfficial(ag, senior);
        }
        if (best == p.holder) {
            p.acting = false;
            log(LogCategory::Leadership, 1,
                at(w.officials, best).name + " is confirmed as " + p.title + " of the " + ag.shortName + ".", ag.id);
        } else {
            appoint(ag, k, best, boss == nullptr);
        }
    }
}

/// Once a month a settled chief may replace one deputy or commander, if somebody without a post is clearly better in the
/// chief's eyes. Leaders get half a year to show what they can do.
void Simulation::reviewCommanders(Agency& ag) {
    const Official* boss = chief(ag);
    if (!boss || ag.positions[0].acting || w.now - ag.positions[0].since < 30 * kDay) return;
    int worst = kNone;
    Id successor = kNone;
    double gain = 0.12;
    for (int k = 1; k < sizeOf(ag.positions); ++k) {
        const Position& p = at(ag.positions, k);
        if (p.holder == kNone || p.acting || w.now - p.since < 180 * kDay) continue;
        for (const auto& o : w.officials) {
            if (!o.available || o.agency != ag.id || postOf(at(w.people, o.person))) continue;
            if (std::any_of(o.memories.begin(), o.memories.end(), [](const Memory& m) { return m.kind == "left_office"; }))
                continue;
            const double better = suitability(o, boss) - suitability(at(w.officials, p.holder), boss);
            if (better > gain) gain = better, worst = k, successor = o.id;
        }
    }
    if (worst != kNone) appoint(ag, worst, successor, false);
}

void Simulation::officialsDay() {
    for (auto& o : w.officials) {
        o.mood *= 0.94;
        o.stress = lerp(o.stress, 0.2 + 0.2 * o.traits[Neuroticism], 0.05);
        o.experience += 1.0 / kDaysPerYear;
    }
    for (auto& ag : w.agencies) fillPosts(ag);
}

void Simulation::policyDay(Agency& ag) {
    // The chief turns directives into practice. Loyal, trusted and competent chiefs follow them closely; others follow their own
    // taste.
    const Official* o = chief(ag);
    const double loyalty = o ? o->loyalty : 0.5, trust = o ? o->directorTrust : 0.5, skill = o ? o->leadership : 0.3;
    const double compliance = clamp01(0.3 + 0.4 * loyalty + 0.3 * trust);
    const double pace = 0.02 + 0.06 * skill;
    const auto priority = [&](Priority p) { return w.priorities[idx(p)] - 0.5; };
    for (int i = 0; i < kPolicyCount; ++i) {
        double wanted = at(ag.directive, i);
        switch (static_cast<Policy>(i)) { // strategic priorities shift every agency's emphasis
        case Policy::VisiblePatrol:
            wanted += 0.3 * priority(Priority::PublicSafety);
            break;
        case Policy::InvestigationFocus:
            wanted += 0.4 * priority(Priority::CrimeReduction);
            break;
        case Policy::ForceRestraint:
        case Policy::Transparency:
            wanted += 0.4 * priority(Priority::CivilLiberties);
            break;
        case Policy::Preparedness:
            wanted += 0.4 * priority(Priority::EmergencyReadiness);
            break;
        default:
            break;
        }
        const double target = clamp01(lerp(o ? at(o->preferences, i) : wanted, wanted, compliance));
        at(ag.effective, i) = lerp(at(ag.effective, i), target, pace);
    }
    // Culture follows the people at the top: the chief most, then the deputies, then the commanders.
    double integrity = 0, seats = 0;
    for (const auto& p : ag.positions)
        if (p.holder != kNone) {
            const double weight = p.role == PostRole::Chief ? 3 : p.role == PostRole::Deputy ? 1.5 : 0.5;
            integrity += weight * at(w.officials, p.holder).integrity;
            seats += weight;
        }
    if (seats > 0)
        ag.culture = lerp(ag.culture,
                          clamp01(integrity / seats * 0.75 + 0.15 * effectOf(ag, Policy::Transparency) +
                                  (reformed(ag, Reform::IndependentOversight) ? 0.1 : 0)),
                          0.004);
}

void Simulation::commanderDecision(Agency& ag) {
    Official* o = chief(ag);
    if (!o) return;
    Rng& r = rng(Stream::Intelligence);

    double skill = 0, morale = 0, fleet = 0;
    int people = 0, ready = 0;
    for (const auto& p : w.people)
        if (p.agency == ag.id && p.status == PersonStatus::Active) skill += p.skill, morale += p.morale, ++people;
    for (Id v : ag.vehicles) {
        const Vehicle& c = at(w.vehicles, v);
        if (c.status == VehicleStatus::WrittenOff) continue;
        fleet += c.condition;
        ++ready;
    }
    if (people) skill /= people, morale /= people;
    if (ready) fleet /= ready;
    double confidence = 0;
    for (const auto& d : w.districts) confidence += d.confidence / static_cast<double>(w.districts.size());
    const AgencyStats& m = ag.monthStats;
    const double lateness = m.responses ? clamp01(m.responseSeconds / m.responses / 1200) : 0;
    const double lost = clamp01(static_cast<double>(m.expired) / std::max(1, m.expired + m.resolved) * 2);
    const double monthly = w.securityEnvelope * ag.budgetShare / 12;
    const double poverty = clamp01(0.5 - ag.balance / std::max(1.0, monthly) * 0.5);

    int weakest = kNone;
    for (int i = 0; i < sizeOf(ag.cooperation); ++i)
        if (i != ag.id && (weakest == kNone || at(ag.cooperation, i) < at(ag.cooperation, weakest))) weakest = i;
    const int nextReform = [&] {
        for (int k = 0; k < kReformCount; ++k) {
            bool used = false;
            for (const auto& f : ag.reforms) used |= static_cast<int>(f.kind) == k;
            for (const auto& q : w.requests)
                used |= q.open && q.agency == ag.id && q.kind == RequestKind::Reform && q.detail == k;
            if (!used) return k;
        }
        return kNone;
    }();
    bool pendingMoney = false, pendingFleet = false;
    for (const auto& q : w.requests) {
        pendingMoney |= q.open && q.agency == ag.id && q.kind == RequestKind::Funding;
        pendingFleet |= q.open && q.agency == ag.id && q.kind == RequestKind::Vehicles;
    }

    // Utility of each option: need for it, times how well it suits the person.
    const auto& T = o->traits;
    std::array<double, static_cast<size_t>(Option::Count)> u{};
    u[idx(Option::HoldCourse)] = 0.30 + 0.15 * T[Conscientiousness] - 0.10 * T[Openness];
    u[idx(Option::RequestFunding)] = pendingMoney ? 0 : poverty * (0.8 + 0.5 * o->communication);
    u[idx(Option::TrainingProgramme)] = (1 - skill) * (0.5 + 0.6 * T[Conscientiousness]) * (1 - poverty);
    u[idx(Option::CommunityOutreach)] = (1 - confidence) * (0.4 + 0.5 * T[Agreeableness] + 0.3 * o->communication);
    u[idx(Option::PatrolSurge)] = (0.6 * lateness + 0.5 * lost) * (0.6 + 0.5 * T[Extraversion]);
    u[idx(Option::InternalReview)] = (1 - ag.culture) * (0.3 + 0.9 * o->integrity);
    u[idx(Option::ProposeReform)] =
        nextReform == kNone ? 0 : (0.8 - 0.5 * ag.reputation) * (0.2 + 0.7 * T[Openness]) * (1 - 0.5 * poverty);
    u[idx(Option::FleetOverhaul)] = (1 - fleet) * 1.4 * (1 - poverty);
    u[idx(Option::BuildTies)] = weakest == kNone ? 0 : (1 - at(ag.cooperation, weakest)) * (0.25 + 0.5 * T[Agreeableness]);
    u[idx(Option::ExpandFleet)] = pendingFleet || ag.vehicles.empty() ? 0 : (0.7 * lost + 0.4 * lateness) * (1 - poverty);
    const double vacant = 1 - static_cast<double>(headcount(ag)) / std::max(1, ag.authorisedStrength);
    Id ally = kNone; // the closest partner that also investigates and is free
    const auto engaged = [&](Id a) {
        for (const auto& j : w.jointOperations)
            if (!j.complete && (j.a == a || j.b == a)) return true;
        return false;
    };
    if (ag.can[idx(Capability::Investigation)] && !engaged(ag.id))
        for (const auto& other : w.agencies)
            if (other.id != ag.id && other.can[idx(Capability::Investigation)] && !engaged(other.id) &&
                (ally == kNone || at(ag.cooperation, other.id) > at(ag.cooperation, ally)))
                ally = other.id;
    int open = 0;
    for (const auto& v : w.investigations) open += v.open && v.agency == ag.id;
    u[idx(Option::RecruitmentDrive)] = 2.5 * std::max(0.0, vacant - 0.04) * (0.6 + 0.5 * o->communication) * (1 - poverty);
    u[idx(Option::WelfareProgramme)] = (1 - morale) * (0.5 + 0.7 * T[Agreeableness]) * (1 - poverty);
    u[idx(Option::JointOperation)] = ally == kNone || at(ag.cooperation, ally) < 0.5
                                         ? 0
                                         : at(ag.cooperation, ally) * std::min(1.0, open / 8.0) * (0.4 + 0.6 * T[Openness]);
    for (size_t i = 0; i < u.size(); ++i) {
        if (u[i] <= 0) continue;
        u[i] += r.normal(0, 0.02 + 0.05 * o->stress); // stress makes judgement less consistent
        if (cognition) u[i] += std::clamp(cognition->bias(*o, ag, static_cast<Option>(i)), -kMaxBias, kMaxBias);
        if (o->adviceOption == static_cast<int>(i)) u[i] += std::clamp(o->adviceBias, -1.0, 1.0) * kMaxBias;
    }
    o->adviceOption = kNone;
    const size_t best = static_cast<size_t>(std::max_element(u.begin(), u.end()) - u.begin());
    double second = -1;
    size_t runnerUp = 0;
    for (size_t i = 0; i < u.size(); ++i)
        if (i != best && u[i] > second) second = u[i], runnerUp = i;

    const auto spend = [&](double v) {
        ag.balance -= v;
        ag.spentTraining += v;
    };
    const auto shift = [&](Policy p, double v) { ag.effective[idx(p)] = clamp01(ag.effective[idx(p)] + v); };
    const auto request = [&](RequestKind k, int detail, double amount, std::string text) {
        Request q;
        q.id = sizeOf(w.requests);
        q.agency = ag.id;
        q.kind = k;
        q.detail = detail;
        q.amount = amount;
        q.created = w.now;
        q.text = std::move(text);
        w.requests.push_back(std::move(q));
    };
    switch (static_cast<Option>(best)) {
    case Option::RequestFunding:
        request(RequestKind::Funding, 0, monthly * 0.25, "supplementary funding to cover a shortfall");
        break;
    case Option::TrainingProgramme:
        spend(900.0 * people);
        for (auto& p : w.people)
            if (p.agency == ag.id && p.status == PersonStatus::Active) p.skill = clamp01(p.skill + 0.012);
        break;
    case Option::CommunityOutreach:
        spend(350.0 * people);
        shift(Policy::CommunityEngagement, 0.08);
        ag.reputation = clamp01(ag.reputation + 0.01 + 0.015 * o->communication);
        break;
    case Option::PatrolSurge:
        shift(Policy::VisiblePatrol, 0.12);
        shift(Policy::OvertimeUse, 0.08);
        break;
    case Option::InternalReview:
        ag.culture = clamp01(ag.culture + 0.02 + 0.02 * o->integrity);
        for (auto& p : w.people)
            if (p.agency == ag.id) p.morale = clamp01(p.morale - 0.02);
        break;
    case Option::ProposeReform:
        request(RequestKind::Reform, nextReform, 0, std::string("approval to begin a reform: ") + kReformNames[nextReform]);
        break;
    case Option::FleetOverhaul:
        for (Id v : ag.vehicles) {
            Vehicle& c = at(w.vehicles, v);
            if (c.status == VehicleStatus::WrittenOff || c.condition > 0.85) continue;
            c.condition = std::min(1.0, c.condition + 0.12);
            ag.balance -= 2600;
            ag.spentFleet += 2600;
        }
        break;
    case Option::BuildTies:
        at(ag.cooperation, weakest) = at(at(w.agencies, weakest).cooperation, ag.id) =
            clamp01(at(ag.cooperation, weakest) + 0.06 + 0.06 * T[Agreeableness]);
        break;
    case Option::ExpandFleet: {
        const VehicleKind k = at(w.vehicles, ag.vehicles[0]).kind;
        request(RequestKind::Vehicles, static_cast<int>(k), k == VehicleKind::FireEngine ? 780000 : 90000,
                std::string("an additional vehicle: ") + kVehicleKindNames[idx(k)]);
        break;
    }
    case Option::RecruitmentDrive:
        spend(250.0 * people);
        ag.recruitDrive = 0.4 + 0.6 * o->communication;
        break;
    case Option::WelfareProgramme:
        ag.balance -= 400.0 * people;
        ag.spentWelfare += 400.0 * people;
        shift(Policy::StaffWelfare, 0.08);
        for (auto& p : w.people)
            if (p.agency == ag.id && p.status == PersonStatus::Active)
                p.morale = clamp01(p.morale + 0.015 + 0.015 * o->communication);
        break;
    case Option::JointOperation:
        w.jointOperations.push_back({ag.id, ally, w.now, w.now + 60 * kDay, false});
        spend(300.0 * people);
        log(LogCategory::Agency, 1,
            "The " + ag.shortName + " and the " + at(w.agencies, ally).shortName + " begin a joint operation of two months.",
            ag.id);
        break;
    default:
        break;
    }

    remember(*o, lost > 0.3 ? "hard_month" : "steady_month", lost > 0.3 ? -0.5 * lost : 0.15, 0.3 + 0.4 * lost);
    o->lastDecision = kOptionNames[best];
    o->lastReason = std::string("chose ") + kOptionNames[best] + " (" + percent(u[best]) + ") over " + kOptionNames[runnerUp] +
                    " (" + percent(second) + "); staff skill " + percent(skill) + ", morale " + percent(morale) + ", fleet " +
                    percent(fleet) + ", public confidence " + percent(confidence) + ", budget pressure " + percent(poverty);
    log(LogCategory::Leadership, 0, o->name + " (" + ag.shortName + ") " + o->lastReason + ".", ag.id);
}

} // namespace metro
