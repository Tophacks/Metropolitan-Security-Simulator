// SPDX-License-Identifier: Apache-2.0
// The structure of an agency: posts, divisions, district commands and branches, and how well its leaders run each branch.
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr int bit(Branch b) { return 1 << static_cast<int>(b); }
constexpr int kFieldBranches = bit(Branch::Patrol) | bit(Branch::Investigation) | bit(Branch::Communications);
constexpr int kStaffBranches = bit(Branch::Administration) | bit(Branch::ProfessionalStandards) | bit(Branch::Training);
constexpr int kLargeAgency = 60; ///< from this size on, division and district commanders no longer take field shifts
constexpr double kNobody = 0.25; ///< how well a branch runs when a post above it is empty

constexpr const char* kChiefTitles[] = {"Chief of Police", "Commissioner", "Commissioner", "Commissioner", "Director", "Chief"};
/// Shares by tier, in the order of Branch.
constexpr double kStaffing[][kBranchCount] = {{0.66, 0.12, 0.06, 0.04, 0.05, 0.07}, {0.66, 0.12, 0.06, 0.04, 0.05, 0.07},
                                              {0.58, 0.20, 0.07, 0.04, 0.05, 0.06}, {0.72, 0.04, 0.06, 0.04, 0.06, 0.08},
                                              {0.70, 0.08, 0.07, 0.04, 0.05, 0.06}, {0.78, 0.02, 0.06, 0.03, 0.05, 0.06}};

int branchSet(const std::vector<std::string>& names) {
    int set = 0;
    for (const auto& n : names) set |= 1 << indexOfName(kBranchNames, n);
    return set;
}
} // namespace

void Simulation::organise(Agency& ag, const AgencyDef& def) {
    const OrganisationDef& o = def.organisation;
    ag.tier = static_cast<AgencyTier>(indexOfName(kAgencyTierNames, o.tier));
    ag.supervisorShare = o.supervisorShare > 0 ? o.supervisorShare : 0.2;
    ag.academyDays = o.academyDays;
    ag.probationDays = o.probationDays;
    ag.retirementAge = o.retirementAge;

    for (int b = 0; b < kBranchCount; ++b) at(ag.staffing, b) = o.staffing.empty() ? kStaffing[idx(ag.tier)][b] : 0;
    for (const auto& s : o.staffing) at(ag.staffing, indexOfName(kBranchNames, s.first)) = s.second;
    double total = 0;
    for (double s : ag.staffing) total += s;
    for (double& s : ag.staffing) s /= total;

    std::vector<Position> posts;
    const auto post = [&](std::string title, PostRole role, int branches, Id district = kNone) {
        Position p;
        p.title = std::move(title);
        p.role = role;
        p.branches = branches;
        p.district = district;
        posts.push_back(std::move(p));
    };
    post(o.chiefTitle.empty() ? kChiefTitles[idx(ag.tier)] : o.chiefTitle, PostRole::Chief, kFieldBranches | kStaffBranches);
    for (const auto& d : o.deputies) post(d.title, PostRole::Deputy, branchSet(d.branches));
    if (o.deputies.empty()) {
        post("Deputy, Operations", PostRole::Deputy, kFieldBranches);
        post("Deputy, Administration", PostRole::Deputy, kStaffBranches);
    }
    for (const auto& d : o.divisions)
        post(d.commander.empty() ? "Commander, " + d.name : d.commander, PostRole::DivisionCommander, branchSet(d.branches));
    if (o.divisions.empty() && def.strength >= kLargeAgency) {
        post("Commander, Patrol Division", PostRole::DivisionCommander, bit(Branch::Patrol));
        post("Commander, Investigations Division", PostRole::DivisionCommander, bit(Branch::Investigation));
        post("Commander, Support Services", PostRole::DivisionCommander,
             bit(Branch::Administration) | bit(Branch::Communications));
        post("Commander, Standards and Training", PostRole::DivisionCommander,
             bit(Branch::ProfessionalStandards) | bit(Branch::Training));
    } else if (o.divisions.empty() && def.strength >= 12) {
        post("Commander, Operations Division", PostRole::DivisionCommander, bit(Branch::Patrol) | bit(Branch::Investigation));
        post("Commander, Support Division", PostRole::DivisionCommander, kStaffBranches | bit(Branch::Communications));
    }
    for (const auto& c : o.districts)
        for (const auto& d : w.districts)
            if (d.key == c.district)
                post(c.commander.empty() ? "Commander, " + d.name + " District" : c.commander, PostRole::DistrictCommander,
                     bit(Branch::Patrol), d.id);
    if (o.districts.empty() && def.strength >= 12) {
        std::vector<Id> seen;
        for (Id f : ag.facilities) {
            const Id d = at(w.buildings, f).district;
            if (std::count(seen.begin(), seen.end(), d)) continue;
            seen.push_back(d);
            post("Commander, " + at(w.districts, d).name + " District", PostRole::DistrictCommander, bit(Branch::Patrol), d);
        }
    }
    // Holders of the same posts stay where they are when an older save is converted.
    for (size_t i = 0; i < ag.positions.size() && i < posts.size(); ++i) {
        posts[i].holder = ag.positions[i].holder;
        posts[i].acting = ag.positions[i].acting;
        posts[i].since = ag.positions[i].since;
    }
    ag.positions = std::move(posts);
}

const Position* Simulation::postOf(const Person& p) const {
    if (p.official == kNone) return nullptr;
    for (const auto& q : at(w.agencies, p.agency).positions)
        if (q.holder == p.official) return &q;
    return nullptr;
}

bool Simulation::holdsPost(const Person& p) const {
    const Position* q = postOf(p);
    return q && (q->role <= PostRole::Deputy || at(w.agencies, p.agency).authorisedStrength >= kLargeAgency);
}

Branch Simulation::mainBranch(const Agency& ag) const {
    return static_cast<Branch>(std::max_element(ag.staffing.begin(), ag.staffing.end()) - ag.staffing.begin());
}

int Simulation::staffTarget(const Agency& ag, Branch branch) const {
    int total = ag.authorisedStrength;
    for (const auto& p : ag.positions) total -= p.role <= PostRole::Deputy || ag.authorisedStrength >= kLargeAgency;
    // Every department exists, however small. The largest branch takes what the others leave.
    const auto share = [&](size_t b) { return std::max(1, static_cast<int>(total * ag.staffing[b] + 0.5)); };
    if (branch != mainBranch(ag)) return share(idx(branch));
    for (size_t b = 0; b < ag.staffing.size(); ++b)
        if (b != idx(branch)) total -= share(b);
    return std::max(1, total);
}

int Simulation::branchStrength(const Agency& ag, Branch branch) const {
    int n = 0;
    for (const auto& p : w.people)
        n += p.agency == ag.id && p.status < PersonStatus::Retired && p.branch == branch && !holdsPost(p);
    return n;
}

void Simulation::assignBranches(Agency& ag) {
    std::array<int, kBranchCount> filled{}, target{};
    for (int b = 0; b < kBranchCount; ++b) at(target, b) = staffTarget(ag, static_cast<Branch>(b));
    size_t station = 0;
    const auto place = [&](Person& p, Branch b, bool counts) {
        p.branch = b;
        if (counts) p.shift = filled[idx(b)]++ % 3;
        p.district = at(w.buildings, ag.facilities[station++ % ag.facilities.size()]).district;
        // Reviews are spread over half a year, so that supervisors are never all writing at once.
        p.nextReview = w.now + (1 + p.id * 37 % 180) * kDay;
    };
    const auto serves = [&](const Person& p) { return p.agency == ag.id && p.status < PersonStatus::Retired; };
    for (auto& p : w.people) { // commanders belong to the branch they command
        const Position* q = serves(p) ? postOf(p) : nullptr;
        if (!q) continue;
        int b = 0;
        while (!(q->branches >> b & 1)) ++b;
        place(p, q->role <= PostRole::Deputy ? Branch::Administration : static_cast<Branch>(b), !holdsPost(p));
        if (q->district != kNone) p.district = q->district;
    }
    for (auto& p : w.people) {
        if (!serves(p) || postOf(p)) continue;
        int best = 0;
        for (int b = 1; b < kBranchCount; ++b)
            if (at(filled, b) * at(target, best) < at(filled, best) * at(target, b)) best = b;
        place(p, static_cast<Branch>(best), true);
    }
}

// --- Leadership -------------------------------------------------------------------------------------------------------------

double Simulation::leadershipOf(const Position& p, Branch b) const {
    if (p.holder == kNone) return kNobody;
    const Official& o = at(w.officials, p.holder);
    const double fit = b == Branch::Patrol || b == Branch::Communications ? o.crisis
                       : b == Branch::ProfessionalStandards               ? o.integrity
                                                                          : o.traits[1]; // conscientiousness
    const double quality =
        0.5 * o.leadership + 0.2 * o.communication + 0.15 * o.integrity + 0.15 * fit - 0.1 * std::max(0.0, o.stress - 0.4);
    // It takes about two months to learn a post, so frequent changes at the top cost effectiveness whoever is chosen.
    const double learned = std::min(1.0, static_cast<double>(w.now - p.since) / (60.0 * kDay));
    return clamp01(quality * (0.75 + 0.25 * learned) * (p.acting ? 0.92 : 1.0));
}

double Simulation::commandTarget(const Agency& ag, Branch b) const {
    // Each level is the mean of the posts above the branch. A level that does not exist leaves its weight to the others.
    constexpr double weight[] = {0.4, 0.25, 0.2, 0.15};
    double sum = 0, total = 0;
    for (int role = 0; role < kPostRoleCount; ++role) {
        double quality = 0;
        int posts = 0;
        for (const auto& p : ag.positions)
            if (p.role == static_cast<PostRole>(role) && p.branches >> static_cast<int>(b) & 1)
                quality += leadershipOf(p, b), ++posts;
        if (!posts) continue;
        sum += weight[role] * quality / posts;
        total += weight[role];
    }
    return total > 0 ? sum / total : kNobody;
}

void Simulation::commandDay(Agency& ag) {
    ag.backlog *= 0.995; // very old reports are closed unfinished
    // Habits outlast the people who made them: a new team is felt within weeks and fully established after months.
    for (int b = 0; b < kBranchCount; ++b)
        at(ag.command, b) = lerp(at(ag.command, b), commandTarget(ag, static_cast<Branch>(b)), 0.025);

    int standards = 0;
    for (const auto& p : w.people)
        standards += p.agency == ag.id && p.branch == Branch::ProfessionalStandards && p.status == PersonStatus::Active &&
                     p.leaveUntil <= w.now;
    const double cover = std::min(1.0, standards / std::max(1.0, 0.04 * ag.authorisedStrength));
    ag.vigilance = lerp(ag.vigilance, cover * (0.15 + 0.6 * commandOf(ag, Branch::ProfessionalStandards)), 0.05);
}

double Simulation::commandMean(const Agency& ag) const {
    double sum = 0;
    for (double c : ag.command) sum += c;
    return sum / kBranchCount;
}

// --- Older saves ------------------------------------------------------------------------------------------------------------

namespace {
/// Before agencies had departments there were ten policies and nine random streams.
void widen(Json& node) {
    for (auto& m : node.members) {
        if (m.first == "dir" || m.first == "eff" || m.first == "prefs") {
            Json level;
            level.type = Json::Type::Double;
            level.number = 0.5;
            if (m.second.type == Json::Type::Array)
                while (m.second.items.size() < static_cast<size_t>(kPolicyCount)) m.second.items.push_back(level);
        }
    }
}
} // namespace

void Simulation::widenOldSave(Json& root) {
    for (auto& m : root.members) {
        if (m.first == "agencies" || m.first == "officials")
            for (auto& i : m.second.items) widen(i);
        if (m.first == "rng" && m.second.type == Json::Type::Array && !m.second.items.empty())
            while (m.second.items.size() < static_cast<size_t>(Stream::Count)) m.second.items.push_back(m.second.items.front());
    }
}

/// Gives a city from before that time departments, branches and commanders.
void Simulation::adoptOrganisation() {
    rng(Stream::Operations).state = fnv1a("operations", w.seed);
    for (auto& ag : w.agencies) {
        organise(ag, at(w.scenario.agencies, ag.id));
        // The posts that did not exist go to the most senior members without one.
        for (int k = 0; k < sizeOf(ag.positions); ++k) {
            if (at(ag.positions, k).role <= PostRole::Deputy) continue;
            Id best = kNone;
            for (const auto& p : w.people)
                if (p.agency == ag.id && p.status == PersonStatus::Active && !postOf(p) &&
                    (p.official == kNone || at(w.officials, p.official).available) &&
                    (best == kNone || p.rank * 10 + p.experience > at(w.people, best).rank * 10 + at(w.people, best).experience))
                    best = p.id;
            if (best == kNone) continue;
            if (at(w.people, best).official == kNone) createOfficial(ag, best);
            at(ag.positions, k).holder = at(w.people, best).official;
            at(ag.positions, k).since = w.now - 60 * kDay;
        }
        assignBranches(ag);
        for (int b = 0; b < kBranchCount; ++b) at(ag.command, b) = commandTarget(ag, static_cast<Branch>(b));
    }
    for (auto& v : w.vehicles) {
        v.servicedAt = v.metres;
        v.lastService = w.now - v.id * 7 % 60 * kDay;
    }
    for (auto& u : w.units) {
        u.dutySince = u.shiftStart = w.now;
        u.shiftEnds = endOfShift(w.now);
        for (Id p : u.crew) at(w.people, p).onDuty = true;
    }
}

} // namespace metro
