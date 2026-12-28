// SPDX-License-Identifier: Apache-2.0
// Careers: recruitment, academy, probation, reviews, leave, rosters, transfers, promotion and retirement. None of it needs
// orders; the Director's policies and the quality of the leaders decide how well it goes.
#include "Establishment/Establishment.h"
#include "World/Identity.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr const char* kRanks[] = {"constable", "sergeant", "inspector", "superintendent"};
constexpr double kRankShare[] = {1.0, 0.2, 0.08, 0.03}; ///< posts per head; the sergeants' share is set per agency
constexpr double kRecruitCost = 9000;
constexpr int kDeskTrainingDays = 45; ///< clerks and dispatchers learn on the job after a short course
constexpr double kExcellent = 0.79, kWeak = 0.58, kUnfit = 0.46;
constexpr const char* kBranchLabels[] = {"patrol",   "investigations", "administration", "professional standards",
                                         "training", "communications"};

double rankShare(const Agency& ag, int rank) { return rank == 1 ? ag.supervisorShare : kRankShare[rank]; }
bool deskTrade(Branch b) { return b == Branch::Administration || b == Branch::Communications; }
} // namespace

Id Simulation::createPerson(Agency& ag, double age, double experience, int rank) {
    Rng& r = rng(Stream::Institutions);
    Person p;
    p.id = sizeOf(w.people);
    p.agency = ag.id;
    p.name = metro::makeName(r);
    p.rank = rank;
    p.shift = p.id % 3;
    p.ageYears = age;
    p.experience = experience;
    p.hired = w.now - static_cast<SimTime>(experience * kDaysPerYear) * kDay;
    p.lastPromotion = p.hired;
    p.skill = clamp01(r.normal(0.42, 0.1) + std::min(experience, 20.0) * 0.015);
    p.integrity = clamp01(r.normal(0.8, 0.1));
    p.morale = clamp01(r.normal(0.62, 0.1));
    if (!parking_->spaces.empty()) { // someone who already lives here takes the job
        Rng own{w.seed ^ static_cast<uint64_t>(p.id + 1) * 0xD1B54A32D192ED03ull};
        settleOfficer(p, own);
        p.body.at = {PlaceKind::Building, p.home};
        if (p.home != kNone && own.chance(0.75)) giveCar(p.body, p.home, kNone, p.id, own);
    }
    w.people.push_back(p);
    if (minds()) createOfficer(p.id);
    return p.id;
}

int Simulation::rankAt(const Agency& ag, double quantile) const {
    const double top = kRankShare[3], inspectors = top + kRankShare[2];
    return quantile < top ? 3 : quantile < inspectors ? 2 : quantile < inspectors + ag.supervisorShare ? 1 : 0;
}

double Simulation::supervision(const Agency& ag) const {
    int members = 0, supervisors = 0;
    for (const auto& p : w.people)
        if (p.agency == ag.id && p.status == PersonStatus::Active) ++members, supervisors += p.rank > 0;
    const double cover = std::min(1.0, supervisors / std::max(1.0, members * ag.supervisorShare));
    return clamp01(0.5 * cover + 0.8 * (commandMean(ag) - 0.3));
}

/// How fast members learn: instructors, their commander and the money the Director lets training have.
double Simulation::trainingIndex(const Agency& ag) const {
    int instructors = 0;
    for (const auto& p : w.people)
        instructors += p.agency == ag.id && p.branch == Branch::Training && p.status == PersonStatus::Active;
    const double cover = std::min(1.0, instructors / std::max(1.0, 0.045 * ag.authorisedStrength));
    return clamp01((0.6 * commandOf(ag, Branch::Training) + 0.4 * effectOf(ag, Policy::TrainingInvestment)) *
                   (0.4 + 0.6 * cover));
}

// --- Every day --------------------------------------------------------------------------------------------------------------

void Simulation::personnelDay(Agency& ag) {
    Rng& r = rng(Stream::Operations);
    const double relief = reformed(ag, Reform::ShiftModernisation) ? 0.17 : 0.13;
    const double paperwork = std::min(1.0, ag.backlog / std::max(1.0, 1.5 * ag.authorisedStrength));
    const double target = 0.45 + 0.2 * ag.culture + 0.15 * ag.reputation + (ag.balance > 0 ? 0.08 : -0.12) +
                          0.6 * (commandMean(ag) - 0.6) + 0.15 * (effectOf(ag, Policy::StaffWelfare) - 0.5) - 0.06 * paperwork;
    const double learning = trainingIndex(ag), oversight = supervision(ag);
    int away = 0, serving = 0;
    for (const auto& p : w.people)
        if (p.agency == ag.id && p.status == PersonStatus::Active) ++serving, away += p.leaveUntil > w.now;

    for (auto& p : w.people) {
        if (p.agency != ag.id || p.status >= PersonStatus::Retired) continue;
        const bool onLeave = p.leaveUntil > w.now;
        p.fatigue = std::max(0.0, p.fatigue - (onLeave ? 0.3 : relief));
        p.morale = lerp(p.morale, clamp01(target - 0.2 * p.fatigue + (onLeave ? 0.05 : 0)), 0.03);
        p.experience += 1.0 / kDaysPerYear;
        p.ageYears += 1.0 / kDaysPerYear;
        // Skill fades slowly and is kept up by practice and training.
        p.skill = clamp01(p.skill + 0.0004 * learning * (1 - p.skill) - 0.00008 * p.skill);
        if (p.status != PersonStatus::Active) continue;

        // Leave: about five weeks a year, never more than an eighth of the agency at once.
        const bool asks = r.chance(1.0 / 80);
        if (asks && !onLeave && p.unit == kNone && away * 8 < serving) {
            p.leaveUntil = w.now + 8 * kDay;
            ++away;
        }
        if (p.probationUntil && p.probationUntil <= w.now)
            endProbation(ag, p, oversight);
        else if (p.nextReview <= w.now)
            review(ag, p, oversight);
    }
}

double Simulation::review(Agency& ag, Person& p, double supervisorCare) {
    const double noise = rng(Stream::Operations).normal(0, 0.02 + 0.07 * (1 - supervisorCare));
    const double fieldWork = p.branch == Branch::Patrol ? std::min(1.0, p.handled / 20.0) : 0.6;
    p.rating = clamp01(0.5 * p.skill + 0.25 * p.integrity + 0.15 * p.morale + 0.1 * fieldWork - 0.06 * p.complaints + noise);
    p.nextReview = w.now + 180 * kDay;
    p.handled = 0;
    ++ag.ops.reviews;
    if (p.rating >= kExcellent) {
        ++p.commendations;
        p.morale = clamp01(p.morale + 0.04);
    } else if (p.rating < kWeak) { // coaching: useful, not enjoyable, and better with good supervisors
        p.skill = clamp01(p.skill + 0.03 * supervisorCare);
        p.morale = clamp01(p.morale - 0.03);
        p.complaints = std::max(0, p.complaints - 1);
        ++ag.ops.coached;
    }
    return p.rating;
}

void Simulation::endProbation(Agency& ag, Person& p, double supervisorCare) {
    const double rating = review(ag, p, supervisorCare);
    if (rating < kUnfit && p.probationExtended && p.unit == kNone) {
        p.status = PersonStatus::Dismissed;
        p.probationUntil = 0;
        leaveService(p);
        ++ag.ops.released;
        ++ag.stats.left;
        ++ag.monthStats.left;
        log(LogCategory::Agency, 0, p.name + " is released from the " + ag.shortName + " at the end of probation.", ag.id);
    } else if (rating < kWeak - 0.02 && !p.probationExtended) {
        p.probationExtended = true;
        p.probationUntil = w.now + 90 * kDay;
    } else if (rating >= kUnfit) {
        p.probationUntil = 0;
        ++ag.ops.confirmed;
        log(LogCategory::Agency, 0, p.name + " completes probation in the " + ag.shortName + ".", ag.id);
    } else { // unfit but out on a call at midnight: decided tomorrow
        p.probationUntil = w.now + kDay;
    }
}

/// The last day at work.
void Simulation::leaveService(Person& p) {
    p.onDuty = false;
    if (minds()) shiftEnd(p.id);
}

void Simulation::personRecovered(Id person) {
    Person& p = at(w.people, person);
    if (p.statusUntil > w.now) return; // extended in the meantime
    if (p.status == PersonStatus::Training) graduate(p);
    if (p.status == PersonStatus::Injured || p.status == PersonStatus::Suspended) p.status = PersonStatus::Active;
    if (minds() && p.status == PersonStatus::Active && officer(person).mode == DutyMode::Unavailable)
        enter(person, DutyMode::OffDuty, Activity::None);
}

void Simulation::graduate(Person& p) {
    Agency& ag = at(w.agencies, p.agency);
    const double course = trainingIndex(ag);
    const double pass = clamp01(0.88 + 0.3 * (course - 0.5) + 0.4 * (p.skill - 0.42));
    if (!rng(Stream::Operations).chance(pass)) {
        p.status = PersonStatus::Resigned;
        ++ag.ops.academyFailures;
        ++ag.stats.left;
        ++ag.monthStats.left;
        log(LogCategory::Agency, 0, p.name + " leaves the " + ag.shortName + " academy without graduating.", ag.id);
        return;
    }
    p.status = PersonStatus::Active;
    p.skill = clamp01(p.skill + 0.02 + 0.08 * course);
    p.probationUntil = w.now + ag.probationDays * kDay;
    p.nextReview = p.probationUntil;
    ++ag.ops.graduates;
    if (minds()) remember(p.id, MemoryKind::Trained, 0.4, 0.5);
    log(LogCategory::Agency, 0, p.name + " graduates and begins probation with the " + ag.shortName + ".", ag.id);
}

// --- Every month ------------------------------------------------------------------------------------------------------------

void Simulation::personnelMonth(Agency& ag) {
    departures(ag);
    promotions(ag);
    transfers(ag);
    recruit(ag);
    balanceRoster(ag);
}

void Simulation::departures(Agency& ag) {
    Rng& r = rng(Stream::Institutions);
    // Below this people look for something else. Officers with experiences of their own are in better spirits on average, so the
    // line lies higher for them and about as many leave in a year.
    const double content = minds() ? 0.75 : 0.68;
    for (auto& p : w.people) {
        if (p.agency != ag.id || p.status >= PersonStatus::Retired) continue;
        // When to go is a personal decision, up to the age limit of the agency.
        const bool old =
            p.ageYears >= ag.retirementAge ||
            (minds() ? wantsToRetire(p) : p.ageYears >= ag.retirementAge - 7 && p.experience >= 25 && r.chance(0.03));
        const bool quits =
            !old && p.official == kNone && p.unit == kNone && r.chance(0.003 + 0.07 * std::max(0.0, content - p.morale));
        if ((!old && !quits) || p.unit != kNone) continue;
        if (p.official != kNone) {
            for (int k = 0; k < sizeOf(ag.positions); ++k)
                if (at(ag.positions, k).holder == p.official) vacate(ag, k, "retired");
            at(w.officials, p.official).available = false;
        }
        p.status = old ? PersonStatus::Retired : PersonStatus::Resigned;
        leaveService(p);
        ++(old ? ag.ops.retired : ag.ops.resigned);
        ++ag.stats.left;
        ++ag.monthStats.left;
        log(LogCategory::Agency, 0,
            p.name + (old ? " retires from the " : " resigns from the ") + ag.shortName + " after " +
                std::to_string(static_cast<int>(p.experience)) + " years.",
            ag.id);
    }
}

void Simulation::promotions(Agency& ag) {
    // Vacant ranks are filled from the rank below, on merit. Low agency culture lets favouritism in.
    Rng& r = rng(Stream::Institutions);
    std::array<int, 4> byRank{};
    for (const auto& p : w.people)
        if (p.agency == ag.id && p.status < PersonStatus::Retired) ++at(byRank, p.rank);
    for (int rank = 3; rank >= 1; --rank) {
        const int posts = std::max(1, static_cast<int>(ag.authorisedStrength * rankShare(ag, rank) + 0.5));
        while (at(byRank, rank) < posts) {
            Person* best = nullptr;
            double bestScore = -1e9;
            for (auto& p : w.people) {
                if (p.agency != ag.id || p.status != PersonStatus::Active || p.rank != rank - 1 || p.experience < rank * 2.5 ||
                    p.probationUntil)
                    continue;
                double merit = 0.6 * p.skill + 0.5 * p.rating + 0.3 * p.integrity + 0.02 * std::min(p.experience, 20.0) +
                               0.05 * std::min(p.commendations, 5) - 0.15 * p.complaints;
                if (minds()) merit += promotionMerit(p, ag);
                const double score = merit + (1 - ag.culture) * 0.6 * r.uniform();
                if (score > bestScore) bestScore = score, best = &p;
            }
            if (!best) break;
            --at(byRank, rank - 1);
            ++at(byRank, rank);
            best->rank = rank;
            best->lastPromotion = w.now;
            best->morale = clamp01(best->morale + 0.1);
            if (minds()) remember(best->id, MemoryKind::Promoted, 0.6, 0.8);
            ++ag.stats.promoted;
            ++ag.monthStats.promoted;
            log(LogCategory::Agency, 0, best->name + " is promoted to " + kRanks[rank] + " in the " + ag.shortName + ".", ag.id);
        }
    }
}

void Simulation::transfers(Agency& ag) {
    const auto movable = [&](const Person& p) {
        return p.agency == ag.id && p.status == PersonStatus::Active && p.unit == kNone && !p.probationUntil && !postOf(p);
    };
    std::array<int, kBranchCount> have{}, want{};
    for (int b = 0; b < kBranchCount; ++b) {
        at(have, b) = branchStrength(ag, static_cast<Branch>(b));
        at(want, b) = staffTarget(ag, static_cast<Branch>(b));
    }
    // Up to one member in forty changes branch each month, from the best staffed to the most depleted one.
    for (int moves = 1 + ag.authorisedStrength / 40; moves > 0; --moves) {
        const auto cover = [&](int b) { return static_cast<double>(at(have, b)) / at(want, b); };
        int thin = 0, full = 0;
        for (int b = 1; b < kBranchCount; ++b) {
            if (cover(b) < cover(thin)) thin = b;
            if (cover(b) > cover(full)) full = b;
        }
        if (at(have, thin) >= at(want, thin) || at(have, full) < 2) break;
        // Not worth it when the move only shifts the gap elsewhere.
        if ((at(have, full) - 1.0) / at(want, full) < cover(thin)) break;
        Person* best = nullptr;
        double bestScore = -1;
        for (auto& p : w.people) {
            if (!movable(p) || static_cast<int>(p.branch) != full || p.experience < 2) continue;
            const double score = static_cast<Branch>(thin) == Branch::ProfessionalStandards ? p.integrity : p.skill;
            if (score > bestScore) bestScore = score, best = &p;
        }
        if (!best) break;
        best->branch = static_cast<Branch>(thin);
        est::Establishment(*this).branchChanged(best->id);
        --at(have, full);
        ++at(have, thin);
        ++ag.ops.transfers;
        log(LogCategory::Agency, 0, best->name + " transfers to " + kBranchLabels[thin] + " in the " + ag.shortName + ".", ag.id);
    }

    // District commands even out. A district whose patrol is thin gets the next volunteer.
    std::vector<Id> districts;
    for (Id f : ag.facilities) districts.push_back(at(w.buildings, f).district);
    if (std::count(districts.begin(), districts.end(), districts[0]) != static_cast<std::ptrdiff_t>(districts.size())) {
        const auto patrol = [&](Id d) {
            int n = 0;
            for (const auto& p : w.people)
                n += p.agency == ag.id && p.status == PersonStatus::Active && p.branch == Branch::Patrol && p.district == d;
            return static_cast<double>(n) / static_cast<double>(std::count(districts.begin(), districts.end(), d));
        };
        Id thin = districts[0], full = districts[0];
        for (Id d : districts) {
            if (patrol(d) < patrol(thin)) thin = d;
            if (patrol(d) > patrol(full)) full = d;
        }
        if (patrol(full) - patrol(thin) >= 2)
            for (auto& p : w.people)
                if (movable(p) && p.branch == Branch::Patrol && p.district == full) {
                    p.district = thin;
                    ++ag.ops.transfers;
                    break;
                }
    }

    // Unhappy but able members look for a better agency of the same kind of work.
    Rng& r = rng(Stream::Operations);
    if (!r.chance(0.5)) return;
    for (auto& p : w.people) {
        if (!movable(p) || p.official != kNone || p.morale > 0.45 || p.experience < 3 || p.rating < 0.55) continue;
        Id to = kNone;
        for (const auto& other : w.agencies)
            if (other.id != ag.id && other.can[idx(Capability::Patrol)] == ag.can[idx(Capability::Patrol)] &&
                (other.tier == AgencyTier::Emergency) == (ag.tier == AgencyTier::Emergency) &&
                other.reputation > ag.reputation + 0.05 && headcount(other) < other.authorisedStrength &&
                (to == kNone || other.reputation > at(w.agencies, to).reputation))
                to = other.id;
        if (to == kNone) continue;
        Agency& next = at(w.agencies, to);
        p.agency = to;
        p.branch = mainBranch(next);
        p.district = at(w.buildings, next.facilities[0]).district;
        p.morale = clamp01(p.morale + 0.15);
        ++ag.stats.left;
        ++ag.monthStats.left;
        ++next.stats.hired;
        ++next.monthStats.hired;
        ++next.ops.transfers;
        log(LogCategory::Agency, 0, p.name + " leaves the " + ag.shortName + " to join the " + next.shortName + ".", ag.id);
        return;
    }
}

void Simulation::recruit(Agency& ag) {
    // Recruitment follows vacancies, money, academy places and the agency's standing with applicants.
    const double drive = ag.recruitDrive;
    ag.recruitDrive = 0;
    // While the agency has no settled chief one place stays open, because the next one may come from outside.
    const bool headless = ag.positions[0].holder == kNone || ag.positions[0].acting;
    const int vacancies = ag.authorisedStrength - headcount(ag) - (headless ? 1 : 0);
    if (vacancies <= 0) return;
    if (ag.balance < 0) {
        log(LogCategory::Agency, 1, ag.shortName + " freezes hiring: the budget is overdrawn.", ag.id);
        return;
    }
    Rng& r = rng(Stream::Institutions);
    const double standards = effectOf(ag, Policy::RecruitmentStandards);
    int instructors = 0, learning = 0;
    for (const auto& p : w.people) {
        if (p.agency != ag.id) continue;
        instructors += p.branch == Branch::Training && p.status == PersonStatus::Active;
        learning += p.status == PersonStatus::Training;
    }
    const double interest =
        r.range(2, 6) * (0.5 + ag.reputation) + ag.authorisedStrength * 0.03 + est::Establishment(*this).extraApplicants(ag);
    const int applicants = std::max(0, static_cast<int>(interest * 3 * (1 + drive)));
    ag.ops.applicants += applicants;
    // Of three applicants about one is accepted; high standards turn more away and slow administration loses some.
    const int accepted =
        static_cast<int>(applicants / 3.0 * (1.3 - 0.6 * standards) * (0.7 + 0.5 * commandOf(ag, Branch::Administration)) + 0.5);
    const int places = 4 + 8 * instructors - learning;
    const int hired = std::clamp(std::min(accepted, places), 0, vacancies);
    std::array<int, kBranchCount> gap{};
    for (int b = 0; b < kBranchCount; ++b)
        at(gap, b) = staffTarget(ag, static_cast<Branch>(b)) - branchStrength(ag, static_cast<Branch>(b));
    for (int i = 0; i < hired; ++i) {
        // Clerks and dispatchers are hired for the desk. Everybody else starts in the main branch and may transfer later.
        Branch branch = mainBranch(ag);
        for (Branch b : {Branch::Administration, Branch::Communications})
            if (gap[idx(b)] > 0) branch = b;
        --gap[idx(branch)];
        const Id id = createPerson(ag, r.range(21, 33), 0, 0);
        Person& p = at(w.people, id);
        p.branch = branch;
        p.district = at(w.buildings, ag.facilities[static_cast<size_t>(id) % ag.facilities.size()]).district;
        p.skill = clamp01(p.skill + 0.16 * (standards - 0.5));
        p.integrity = clamp01(p.integrity + 0.12 * (standards - 0.5));
        p.status = PersonStatus::Training;
        if (minds()) enter(id, DutyMode::Unavailable, Activity::None);
        p.statusUntil = w.now + (deskTrade(branch) ? kDeskTrainingDays : ag.academyDays) * kDay;
        schedule(p.statusUntil, EventType::PersonRecovered, id);
        ag.balance -= kRecruitCost;
        ag.spentTraining += kRecruitCost;
        ++ag.stats.hired;
        ++ag.monthStats.hired;
    }
    if (hired)
        log(LogCategory::Agency, 0,
            ag.shortName + " admits " + std::to_string(hired) + (hired == 1 ? " recruit" : " recruits") + " to training, from " +
                std::to_string(applicants) + " applicants.",
            ag.id);
}

void Simulation::balanceRoster(Agency& ag) {
    for (int b = 0; b < kBranchCount; ++b) {
        std::array<int, 3> n{};
        const auto counts = [&](const Person& p) {
            return p.agency == ag.id && p.status == PersonStatus::Active && static_cast<int>(p.branch) == b && !holdsPost(p);
        };
        for (const auto& p : w.people)
            if (counts(p)) ++at(n, p.shift);
        for (;;) {
            const auto most = std::max_element(n.begin(), n.end()), least = std::min_element(n.begin(), n.end());
            if (*most - *least < 2) break;
            const int from = static_cast<int>(most - n.begin()), to = static_cast<int>(least - n.begin());
            Person* mover = nullptr;
            for (auto& p : w.people)
                if (counts(p) && p.shift == from && p.unit == kNone) mover = &p; // the newest member changes shift
            if (!mover) break;
            mover->shift = to;
            --*most;
            ++*least;
        }
    }
}

} // namespace metro
