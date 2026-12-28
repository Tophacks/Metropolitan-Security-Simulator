// SPDX-License-Identifier: Apache-2.0
// Who an officer is and how that changes: temperament, craft, memory, relationships, health and career.
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace character {
constexpr SimTime kFade = 120 * kDay;            ///< an episode loses half its weight in this time
constexpr SimTime kWarningKept = 2 * 360 * kDay; ///< a sanction leaves the file after two years

double strength(const Episode& e, SimTime now) {
    return e.salience / (1.0 + static_cast<double>(now - e.t) / static_cast<double>(kFade));
}
/// What training teaches about each approach, by kind of scene, before any experience.
constexpr double kTaught[kSituationCount][kApproachCount] = {
    // assess, dialogue, procedure, firm, hold
    {0.48, 0.70, 0.55, 0.15, 0.40}, // assembly
    {0.45, 0.50, 0.66, 0.25, 0.20}, // aid
    {0.45, 0.52, 0.62, 0.28, 0.25}, // service
    {0.48, 0.62, 0.54, 0.45, 0.35}, // conflict
    {0.50, 0.52, 0.52, 0.48, 0.46}, // danger
};
} // namespace character

void Simulation::createOfficer(Id person) {
    const Person& p = at(w.people, person);
    Officer o;
    // Seeded from the city and the person, so the character is the same whenever the record is created.
    Rng seed{w.seed ^ 0x6f6666696365726dull ^ (static_cast<uint64_t>(person) + 1) * 0xD6E8FEB86659FD93ull};
    o.rng.state = seed.next();
    Rng& r = o.rng;

    for (double& t : o.traits) t = clamp01(r.normal(0.5, 0.17));
    const double seasoned = std::min(p.experience, 20.0) * 0.012;
    for (double& c : o.craft) c = clamp01(r.normal(0.36, 0.1) + seasoned + 0.2 * (p.skill - 0.5));
    // People are better at what suits them.
    const auto lean = [&](Craft c, double v) { o.craft[idx(c)] = clamp01(o.craft[idx(c)] + v); };
    lean(Craft::Communication, 0.25 * (o.trait(Trait::Extraversion) - 0.5));
    lean(Craft::DeEscalation, 0.2 * (o.trait(Trait::Agreeableness) - 0.5) - 0.15 * (o.trait(Trait::Neuroticism) - 0.5));
    lean(Craft::Procedure, 0.25 * (o.trait(Trait::Conscientiousness) - 0.5));
    lean(Craft::Judgement, 0.15 * (p.integrity - 0.8) + 0.004 * std::min(p.experience, 20.0));
    for (double& f : o.practice) f = clamp01(r.normal(0.03 * std::min(p.experience, 20.0), 0.08));
    const double spread = 0.14 - 0.004 * std::min(p.experience, 20.0); // novices carry more misconceptions
    for (size_t s = 0; s < kSituationCount; ++s)
        for (size_t k = 0; k < kApproachCount; ++k)
            o.lessons[s * kApproachCount + k] = clamp01(r.normal(character::kTaught[s][k], spread));

    o.health = clamp01(r.normal(0.97 - 0.004 * std::max(0.0, p.ageYears - 30), 0.04));
    o.stress = clamp01(r.normal(0.12 + 0.2 * o.trait(Trait::Neuroticism), 0.05));
    o.deterrence = clamp01(r.normal(0.55, 0.12));
    o.performance = clamp01(0.25 + 0.5 * p.skill + r.normal(0, 0.06));
    o.ambition = clamp01(r.normal(0.72 - 0.008 * p.ageYears, 0.17) + 0.3 * (o.trait(Trait::Extraversion) - 0.5));
    const double limit = at(w.agencies, p.agency).retirementAge; // most people mean to go some years before they have to
    o.retireAge = std::clamp(r.normal(limit - 4, 2.6), limit - 9, limit);
    o.goal = p.ageYears > o.retireAge - 3           ? CareerGoal::Retirement
             : o.ambition > 0.55                    ? CareerGoal::Promotion
             : o.trait(Trait::Openness) > 0.58      ? CareerGoal::Mastery
             : o.trait(Trait::Agreeableness) > 0.55 ? CareerGoal::Community
                                                    : CareerGoal::Stability;
    o.last.fill(w.now - r.between(0, 8) * kHour);
    if (p.status != PersonStatus::Active) o.mode = DutyMode::Unavailable;
    o.watch.resize(w.districts.size());
    for (auto& d : o.watch) d.concern = clamp01(r.normal(0.4, 0.1));
    w.officers.push_back(std::move(o));
}

void Simulation::enableOfficers() {
    w.individualOfficers = true;
    for (Id p = sizeOf(w.officers); p < sizeOf(w.people); ++p) createOfficer(p);
    for (const auto& ag : w.agencies) assignSupervisors(ag);
    // A city converted in mid-shift: everybody on duty carries on from where they are.
    for (const auto& u : w.units) {
        if (u.status == UnitStatus::OffDuty) continue;
        for (Id p : u.crew) shiftStart(p);
        const bool called = u.status == UnitStatus::Responding || u.status == UnitStatus::OnScene;
        if (called || u.status == UnitStatus::Returning) crewSent(u);
        if (u.status == UnitStatus::OnScene) crewArrived(u.id);
        if (u.status == UnitStatus::Returning) crewReleased(u);
        if (u.status == UnitStatus::Patrolling)
            for (Id p : u.crew) enter(p, DutyMode::Field, Activity::Patrol);
        if (u.status == UnitStatus::Station)
            for (size_t k = 1; k < u.crew.size(); ++k) think(u.crew[k], kMinute);
    }
}

void Simulation::assignSupervisors(const Agency& ag) {
    // Members report to the least loaded colleague one rank up, on their own shift if possible.
    std::vector<int> load(w.people.size(), 0);
    std::vector<Id> staff;
    for (const auto& p : w.people)
        if (p.agency == ag.id && p.status < PersonStatus::Retired) staff.push_back(p.id);
    const auto fits = [&](const Person& p, Id boss) {
        if (boss == kNone) return false;
        const Person& b = at(w.people, boss);
        return b.agency == p.agency && b.rank > p.rank && b.status < PersonStatus::Retired;
    };
    for (Id id : staff) {
        Officer& o = mind(id);
        if (!fits(at(w.people, id), o.supervisor)) o.supervisor = kNone;
        if (o.supervisor != kNone) ++at(load, o.supervisor);
    }
    for (Id id : staff) {
        Officer& o = mind(id);
        const Person& p = at(w.people, id);
        if (o.supervisor != kNone) continue;
        int best = 1 << 30;
        for (Id boss : staff) {
            const Person& b = at(w.people, boss);
            if (!fits(p, boss)) continue;
            const int score = (b.rank - p.rank) * 100 + (b.shift == p.shift ? 0 : 20) + at(load, boss);
            if (score < best) best = score, o.supervisor = boss;
        }
        if (o.supervisor != kNone) ++at(load, o.supervisor);
    }
}

// --- Memory and relationships -------------------------------------------------------------------------------------------------

void Simulation::remember(Id person, MemoryKind kind, double valence, double salience, Id other, Id district, int about) {
    Officer& o = mind(person);
    // Bad news weighs more on anxious people; a settled, orderly mind takes it better.
    if (valence < 0) valence *= 0.75 + 0.7 * o.trait(Trait::Neuroticism) - 0.2 * o.trait(Trait::Conscientiousness);
    o.memories.push_back({w.now, kind, valence, clamp01(salience), other, district, about});
    if (o.memories.size() > kOfficerMemories)
        o.memories.erase(std::min_element(o.memories.begin(), o.memories.end(), [&](const Episode& a, const Episode& b) {
            return character::strength(a, w.now) < character::strength(b, w.now);
        }));
    o.mood = std::clamp(o.mood + 0.35 * valence * salience, -1.0, 1.0);
    if (valence < 0) o.stress = clamp01(o.stress - 0.12 * valence * salience);
    Person& p = at(w.people, person);
    p.morale = clamp01(p.morale + 0.05 * valence * salience);
}

double Simulation::recall(const Officer& o, Situation s) const {
    double sum = 0;
    for (const auto& e : o.memories)
        if (e.about == static_cast<int>(s)) sum += e.valence * character::strength(e, w.now);
    return std::clamp(sum, -1.0, 1.0);
}

double Simulation::trustIn(const Officer& o, Id other) const {
    for (const auto& b : o.bonds)
        if (b.other == other) return b.trust;
    return 0;
}

void Simulation::bond(Id person, Id other, double change) {
    if (person == other || other == kNone) return;
    Officer& o = mind(person);
    for (auto& b : o.bonds)
        if (b.other == other) {
            // Early impressions move an opinion more than the hundredth meeting.
            b.trust = std::clamp(b.trust + change * (1 + 1.0 / (1 + b.shared)), -1.0, 1.0);
            ++b.shared;
            return;
        }
    o.bonds.push_back({other, std::clamp(change * 2 + 0.1 * (o.trait(Trait::Agreeableness) - 0.5), -1.0, 1.0), 1});
    if (o.bonds.size() > kOfficerRelations) // the faintest acquaintance is forgotten, but not the one just made
        o.bonds.erase(std::min_element(o.bonds.begin(), o.bonds.end() - 1, [](const Bond& a, const Bond& b) {
            return std::abs(a.trust) + 0.02 * std::min(a.shared, 20) < std::abs(b.trust) + 0.02 * std::min(b.shared, 20);
        }));
}

// --- Time passes --------------------------------------------------------------------------------------------------------------

void Simulation::officersDay() {
    for (auto& p : w.people) {
        if (p.status >= PersonStatus::Retired) continue;
        Officer& o = mind(p.id);
        Rng& r = o.rng;
        const double calm = 0.1 + 0.22 * o.trait(Trait::Neuroticism) + 0.12 * p.fatigue + 0.1 * (1 - o.health);
        o.stress = lerp(o.stress, calm, p.unit == kNone && o.mode == DutyMode::OffDuty ? 0.14 : 0.05);
        o.mood *= 0.92;
        // Strain wears health down; it mends when life is calm.
        const double strain = std::max(0.0, o.stress - 0.6) + 0.5 * std::max(0.0, p.fatigue - 0.7);
        const double ceiling = 1 - 0.005 * std::max(0.0, p.ageYears - 30);
        o.health = clamp01(o.health - 0.012 * strain + 0.006 * std::max(0.0, ceiling - o.health));
        p.morale = clamp01(p.morale + 0.004 * o.mood - 0.004 * std::max(0.0, o.stress - 0.5));

        // Life outside work: rare, but remembered.
        if (const double u = r.uniform(); u < 0.004) {
            const bool good = u < 0.0024;
            remember(p.id, good ? MemoryKind::LifeGood : MemoryKind::LifeBad, good ? 0.6 : -0.7, r.range(0.3, 0.9));
        }
        if (o.warnings > 0 && w.now - o.warned > character::kWarningKept) --o.warnings, o.warned = w.now;
        if (o.adviceUntil <= w.now) o.adviceActivity = o.adviceApproach = kNone, o.adviceBias = 0;

        // Overdue paperwork is noticed once, by the person responsible for the author.
        for (auto& d : o.reports) {
            if (o.mode == DutyMode::Unavailable) d.due += kDay; // nobody on leave is expected to write
            if (d.overdue || w.now <= d.due) continue;
            d.overdue = true;
            ruleCheck(Rule::TimelyReport, false);
            const Id late = lapse(p.id, ConductKind::LateReport, 0.12, d.incident);
            if (o.supervisor != kNone) send(MessageKind::Reminder, o.supervisor, p.id, d.incident), expose(late, o.supervisor);
        }

        // Somebody who is worn out or ill goes on leave instead of going on duty.
        const bool ill = r.chance(0.0015 + 0.02 * std::max(0.0, 0.7 - o.health));
        const bool spent = o.stress > 0.85 && r.chance(0.12);
        if ((ill || spent) && p.status == PersonStatus::Active && p.unit == kNone && o.mode == DutyMode::OffDuty) {
            p.status = PersonStatus::Injured;
            p.statusUntil = w.now + static_cast<SimTime>(spent ? r.range(7, 21) : r.range(1, 6)) * kDay;
            schedule(p.statusUntil, EventType::PersonRecovered, p.id);
            enter(p.id, DutyMode::Unavailable, Activity::None);
        }
        if (o.mode == DutyMode::Unavailable) {
            o.stress = std::max(0.05, o.stress - 0.02);
            o.health = clamp01(o.health + 0.01 * std::max(0.0, ceiling - o.health) + 0.002);
        }
    }
}

bool Simulation::wantsToRetire(const Person& p) const {
    const Officer& o = officer(p.id);
    // Contentment, health and strain move the date a person once had in mind.
    const double wish = o.retireAge + 4 * (p.morale - 0.6) + 5 * (o.health - 0.85) - 3 * std::max(0.0, o.stress - 0.4);
    return p.ageYears >= 65 || (p.ageYears >= 54 && p.ageYears >= wish);
}
bool Simulation::wantsPromotion(const Person& p) const {
    const Officer& o = officer(p.id);
    return o.goal == CareerGoal::Promotion || (o.goal != CareerGoal::Retirement && o.ambition > 0.35);
}
double Simulation::promotionMerit(const Person& p, const Agency& ag) const {
    const Officer& o = officer(p.id);
    double merit =
        0.5 * o.performance + 0.3 * o.skill(Craft::Judgement) + 0.15 * o.skill(Craft::Communication) - 0.2 * o.warnings;
    if (!wantsPromotion(p)) merit -= 1; // asked only when nobody else is ready
    // Where the culture is weak, being liked by the supervisor starts to count.
    if (o.supervisor != kNone) merit += (1 - ag.culture) * 0.4 * trustIn(officer(o.supervisor), p.id);
    return merit;
}

void Simulation::officerMonth(Agency& ag) {
    assignSupervisors(ag);
    for (auto& p : w.people) {
        if (p.agency != ag.id || p.status >= PersonStatus::Retired) continue;
        Officer& o = mind(p.id);
        // Being passed over hurts those who wanted it, and in time changes what they want.
        const double waited = static_cast<double>(w.now - p.lastPromotion) / static_cast<double>(kDaysPerYear * kDay);
        if (o.goal == CareerGoal::Promotion && p.rank < 3 && waited > 5 && o.rng.chance(0.05)) {
            remember(p.id, MemoryKind::PassedOver, -0.35, 0.5, o.supervisor);
            o.ambition = clamp01(o.ambition - 0.08);
        }
        if (p.ageYears > o.retireAge - 3)
            o.goal = CareerGoal::Retirement;
        else if (o.stress > 0.7 && o.rng.chance(0.2))
            o.goal = CareerGoal::Stability;
        else if (o.goal == CareerGoal::Promotion && o.ambition < 0.35)
            o.goal = o.trait(Trait::Openness) > 0.5 ? CareerGoal::Mastery : CareerGoal::Community;
        else if (o.goal == CareerGoal::Stability && o.performance > 0.68 && p.morale > 0.65 && o.rng.chance(0.05))
            o.goal = CareerGoal::Promotion, o.ambition = clamp01(o.ambition + 0.15);
    }
}

} // namespace metro
