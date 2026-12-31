// SPDX-License-Identifier: Apache-2.0
// How a chief runs an agency: money, a monthly plan chosen by utility over the chief's own, imperfect view of the agency, a look
// back at earlier decisions, and lawful disagreement with the Director.
//
// Nothing is a flat bonus. An official's qualities decide what the official sees (strategy), values (philosophy), dares (risk),
// learns (adaptability) and can carry through (leadership); outcomes follow from the people, equipment and money that move.
#include "Establishment/Establishment.h"
#include "Institutions/Fleet.h"

#include <algorithm>
#include <cmath>

namespace metro::est {

/// One option and what its author expects of it.
struct Outlook {
    Plan plan = Plan::HoldCourse;
    int detail = 0;
    Scores effect{};
    double cost = 0, risk = 0, upheaval = 0, extra = 0;
    std::string text;
};

namespace {
constexpr double kLookAhead = 0.45; ///< weight of the best follow-up step
constexpr size_t kDecisions = 700;  ///< kept in total; older ones fade from the archive
constexpr SimTime kReviewAfter = 90 * kDay;
constexpr double kFloor = 0.2; ///< below this level a directive on conduct or openness is open to legal challenge

size_t m(Measure k) { return static_cast<size_t>(k); }
double needFor(double seen) { return std::max(0.04, 0.92 - seen); }

/// How well a kind of plan suits a school of management, -1..1.
double affinity(Philosophy f, Plan p) {
    //                                      hold  crea  diss  expa  redu  rCom  rDep  recr  trUp  trDn  fMnt  fEqp  fWel  cut
    //                                      audit ment  coop  poli  spec
    static constexpr double table[][kPlans] = {
        /* steward        */ {0.30, -0.4, 0.40, -0.3, 0.40, 0.10, 0.10, 0.00, 0.00, 0.10, 0.80, -0.2, 0.00, 0.60, 0.40, 0.20,
                              0.00, 0.10, -0.6},
        /* expansionist   */
        {-0.6, 0.90, -0.8, 0.80, -0.7, 0.10, 0.00, 0.50, 0.20, -0.3, -0.5, 0.60, -0.2, -0.8, -0.2, 0.00, 0.00, 0.10, 0.90},
        /* guardian       */
        {0.00, 0.10, -0.1, 0.10, -0.1, 0.10, 0.00, 0.30, 0.30, -0.3, 0.00, -0.3, 0.70, -0.3, 0.50, 0.30, 0.70, 0.60, -0.5},
        /* reformer       */
        {-0.7, 0.30, 0.50, 0.00, 0.20, 0.60, 0.60, 0.20, 0.80, -0.6, 0.00, 0.00, 0.10, -0.2, 0.90, 0.30, 0.30, 0.80, -0.1},
        /* traditionalist */
        {0.90, -0.7, -0.6, -0.2, -0.3, -0.6, -0.5, 0.40, -0.2, 0.10, 0.30, 0.00, 0.60, 0.00, -0.7, 0.50, -0.4, -0.4, -0.3},
        /* operator       */
        {-0.2, 0.30, 0.00, 0.40, 0.00, 0.30, 0.10, 0.30, 0.60, -0.5, 0.30, 0.50, -0.3, -0.4, -0.3, 0.10, 0.20, -0.1, 0.60},
    };
    static_assert(sizeof table / sizeof *table == kPhilosophies);
    return table[static_cast<size_t>(f)][static_cast<size_t>(p)];
}
std::string words(const char* key) {
    std::string t = key;
    std::replace(t.begin(), t.end(), '_', ' ');
    return t;
}
} // namespace

void Establishment::allot(Agency& ag) {
    Institution& i = institution(ag);
    const Id chief = ag.positions[0].holder;
    // Running costs of the divisions come first.
    double overhead = 0;
    for (Id d : divisionsOf(ag.id))
        overhead += (at(e.divisions, d).status == DivisionStatus::Forming ? 0.5 : 1) * facts(at(e.divisions, d).kind).overhead *
                    sizeOf(at(e.divisions, d).members);
    ag.balance -= overhead;
    i.overheads += overhead;

    const double month = income(ag);
    const double finance = chief == kNo ? 0.3 : profile(chief).finance;
    // Weak financial control wastes money that nobody can account for afterwards.
    double waste = month * 0.07 * std::max(0.0, 0.55 - finance);
    // Weak leaders put money into the wrong things as well: needless call-outs, abandoned projects, favours. It shows in the
    // agency's losses, where the Director can find it.
    const double judgement =
        chief == kNo ? 0.3 : 0.5 * official(chief).leadership + 0.3 * official(chief).crisis + 0.2 * official(chief).integrity;
    waste += month * 0.05 * std::max(0.0, 0.6 - judgement);
    ag.balance -= waste;
    i.losses += waste;
    // Careful managers keep a reserve; careless ones spend what is there. Saving for a goal holds money back as well.
    double reserve = month * (0.03 + 0.25 * finance) * (i.goal >= 0 ? 1.3 : 1);
    for (const auto& d : w.damages) // repairs of the agency's own vehicles that still have to be paid
        if (d.kind == TargetKind::Vehicle && d.stage != RecoveryStage::Reopened && at(w.vehicles, d.target).agency == ag.id)
            reserve += std::max(0.0, d.cost - d.paid);
    // What the Director's policies already set aside for training, welfare and equipment is part of the same discretionary money.
    const double release =
        std::clamp(ag.balance - reserve, 0.0, std::max(0.0, month * (0.14 - 0.03 * finance) - s.policySpending(ag)));
    ag.balance -= release;
    for (int a = 0; a < kAccounts; ++a) at(i.funds, a) += release * at(i.split, a);

    // Retain one month's planned discretionary funding plus signed invoices.
    // The old per-account limit could tie up nearly half a month's income in
    // idle accounts and release cash already promised to a supplier.
    const double planned = std::max(0.0, month * (0.14 - 0.03 * finance) - s.policySpending(ag));
    const double policyEquipment = 0.5 * s.policyCosts(ag).equipment;
    for (int a = 0; a < kAccounts; ++a) {
        double most = planned * at(i.split, a);
        if (a == static_cast<int>(Account::Equipment)) most += equipmentCommitments(e, ag.id) + policyEquipment;
        if (a == static_cast<int>(Account::Maintenance)) most += policyEquipment;
        double& fund = at(i.funds, a);
        if (fund > most) ag.balance += fund - most, fund = most;
    }

    // Welfare money is spent as it arrives.
    double& welfare = i.funds[static_cast<size_t>(Account::Welfare)];
    const int staff = std::max(1, s.headcount(ag));
    const double spend = std::min(welfare, 260.0 * staff);
    if (spend > 0) {
        welfare -= spend;
        i.spent[static_cast<size_t>(Account::Welfare)] += spend;
        const double lift = 0.045 * spend / (260.0 * staff);
        for (auto& p : w.people)
            if (p.agency == ag.id && p.status < PersonStatus::Retired) p.morale = clamp01(p.morale + lift * (1 - p.morale));
    }
    // The present chief slowly pulls the division of money toward a personal taste.
    if (chief != kNo) {
        const auto& taste = facts(profile(chief).philosophy).split;
        for (int a = 0; a < kAccounts; ++a)
            at(i.split, a) = lerp(at(i.split, a), at(taste, a), 0.06 + 0.06 * official(chief).leadership);
    }
}

void Establishment::score(Agency& ag) {
    Institution& i = institution(ag);
    double confidence = 0, morale = 0, skill = 0, trained = 0, kit = 0, cooperation = 0;
    for (const auto& d : w.districts) confidence += d.confidence / static_cast<double>(w.districts.size());
    int people = 0, active = 0, vans = 0;
    for (const auto& p : w.people) {
        if (p.agency != ag.id || p.status >= PersonStatus::Retired) continue;
        ++people;
        morale += p.morale;
        skill += p.skill;
        trained += member(p.id).division == kNo ? 0.5 : member(p.id).qualification;
        kit += member(p.id).division == kNo ? 0.7 : member(p.id).kit;
        active += p.status == PersonStatus::Active;
    }
    const double n = std::max(1, people);
    for (Id v : ag.vehicles) vans += at(w.vehicles, v).status != VehicleStatus::WrittenOff;
    for (size_t k = 0; k < ag.cooperation.size(); ++k)
        if (static_cast<Id>(k) != ag.id)
            cooperation += ag.cooperation[k] / static_cast<double>(std::max<size_t>(1, ag.cooperation.size() - 1));
    const AgencyStats& q = ag.monthStats;
    const double month = std::max(1.0, income(ag));
    const double cushion = ag.balance / month;
    const double leaving = q.left / n * 12; // annualised
    const double response = q.responses ? q.responseSeconds / q.responses / 60 : 12;
    double support = 0, posts = 0;
    for (Id d : divisionsOf(ag.id)) {
        const Division& x = at(e.divisions, d);
        support += x.readiness * x.establishment;
        posts += x.establishment;
    }

    Scores now{};
    now[m(Measure::Confidence)] = 0.5 * confidence + 0.5 * ag.reputation;
    now[m(Measure::Morale)] = morale / n;
    now[m(Measure::Retention)] = clamp01(0.6 * people / std::max(1, ag.authorisedStrength) + 0.4 * (1 - 2.5 * leaving));
    // Neither debt nor idle money is good budgeting.
    now[m(Measure::BudgetUse)] = cushion < 0   ? clamp01(0.45 + 0.3 * cushion)
                                 : cushion < 1 ? 0.45 + 0.45 * cushion
                                               : clamp01(0.9 - 0.035 * (cushion - 3 > 0 ? cushion - 3 : 0));
    now[m(Measure::Training)] = 0.5 * skill / n + 0.5 * trained / n;
    now[m(Measure::Availability)] = 0.3 * (ag.vehicles.empty() || !vans ? 0.5 : static_cast<double>(s.vehiclesReady(ag)) / vans) +
                                    0.3 * active / n + 0.4 * (posts > 0 ? support / posts : 0);
    const int ended = q.resolved + q.expired;
    now[m(Measure::Outcomes)] = ended ? clamp01(static_cast<double>(q.resolved) / ended * (1.02 - 0.03 * response) *
                                                (0.72 + 0.3 * (posts > 0 ? support / posts : 0)))
                                : i.scores[m(Measure::Outcomes)] > 0 ? i.scores[m(Measure::Outcomes)]
                                                                     : 0.6;
    now[m(Measure::Conduct)] = clamp01(ag.culture + 0.12 - 1.6 * i.sustained / n);
    now[m(Measure::CivilianSafety)] = 1 / (1 + 0.9 * (i.casualties + 2 * i.harm) / (6 + ended));
    now[m(Measure::Equipment)] = clamp01(kit / n * (1 - 0.6 * i.shortage));
    now[m(Measure::Cooperation)] = w.agencies.size() > 1 ? cooperation : 0.7;
    now[m(Measure::Stability)] = i.stability;
    const bool first = i.scores[0] == 0;
    for (size_t k = 0; k < now.size(); ++k) i.scores[k] = first ? now[k] : lerp(i.scores[k], now[k], 0.4);
    for (double* x : {&i.casualties, &i.harm}) *x *= 0.75;
    i.sustained *= 0.9;
    for (double& x : i.demand) x *= 0.86;
}

double Establishment::index(Id id, const Scores& scores) const {
    const Scores& weight = facts(at(e.profiles, id).philosophy).weights;
    double sum = 0, total = 0;
    for (size_t k = 0; k < scores.size(); ++k) sum += weight[k] * scores[k], total += weight[k];
    return sum / total;
}

void Establishment::month(Agency& ag) {
    if (e.schema == 0) return;
    Institution& i = institution(ag);
    allot(ag);
    score(ag);
    i.months.push_back(i.scores);
    if (i.months.size() > 240) i.months.erase(i.months.begin());
    if (i.recruitPush > 0) --i.recruitPush;
    lookBack(ag);
    mentoring(ag);

    // Organisations calm down by themselves, but slowly; their habits follow the leader even more slowly.
    const Id chief = ag.positions[0].holder;
    const double steady =
        chief == kNo ? 0.45
                     : 0.62 + 0.3 * profile(chief).stability * official(chief).leadership + (ag.positions[0].acting ? -0.1 : 0);
    i.stability = lerp(i.stability, clamp01(steady), 0.07);
    // Conduct follows the example at the top and the conditions people work in, over years and in both directions.
    const double example = chief == kNo ? 0.4 : official(chief).integrity;
    const double decent = 0.24 + 0.55 * example + 0.12 * i.stability - 0.15 * i.shortage - (ag.balance < 0 ? 0.08 : 0);
    ag.culture = lerp(ag.culture, clamp01(decent), 0.025);
    // People notice within weeks whether they are led and told what is going on.
    const double tone =
        chief == kNo ? -0.02 : 0.07 * (official(chief).leadership - 0.5) + 0.03 * (official(chief).communication - 0.5);
    for (auto& p : w.people)
        if (p.agency == ag.id && p.status < PersonStatus::Retired)
            p.morale = clamp01(p.morale + 0.05 * (i.stability - 0.68) + tone);
    if (chief == kNo) return;
    const double pull = 0.012 + 0.02 * official(chief).leadership;
    for (int k = 0; k < kPhilosophies; ++k)
        at(i.ethos, k) = lerp(at(i.ethos, k), k == static_cast<int>(profile(chief).philosophy) ? 1.0 : 0.0, pull);

    plan(ag);
    dissent(ag);
}

void Establishment::plan(Agency& ag) {
    const Id chief = ag.positions[0].holder;
    const Profile& self = profile(chief);
    const Official& person = official(chief);
    const PhilosophyFacts& school = facts(self.philosophy);
    Institution& i = institution(ag);
    Rng& r = e.plans;
    const double n = std::max(1, s.headcount(ag));

    // What the chief believes. Poor judgement blurs the picture; stress and weak nerves blur it further.
    Scores seen = i.scores;
    const double blur = 0.02 + 0.2 * (1 - self.strategy) + 0.08 * person.stress * (1 - self.stability);
    for (double& x : seen) x = clamp01(x + r.normal(0, blur));

    std::vector<Outlook> options;
    const auto add = [&](Plan p, int detail, double cost, double risk, double upheaval,
                         std::initializer_list<std::pair<Measure, double>> effect, std::string text) {
        Outlook o;
        o.plan = p;
        o.detail = detail;
        o.cost = cost;
        o.risk = risk;
        o.upheaval = upheaval;
        for (const auto& [k, x] : effect) o.effect[m(k)] = x;
        o.text = std::move(text);
        options.push_back(std::move(o));
    };
    using M = Measure;
    const double month = income(ag);
    const auto own = divisionsOf(ag.id);
    const int patrol = generalists(ag);
    const double spare = patrol - 0.34 * n;   // general duty must not be hollowed out
    const auto wanted = [&](DivisionKind k) { // recent need for a specialism, 0..1, as this chief judges it
        double x = at(i.demand, static_cast<Id>(k)) / (4 + 0.16 * n);
        if (k == DivisionKind::ProfessionalStandards) x = 2.2 * (0.85 - seen[m(M::Conduct)]) + 0.04 * i.sustained;
        if (k == DivisionKind::TrainingRecruitment)
            x = 1.6 * (0.72 - seen[m(M::Training)]) + 1.2 * (0.95 - seen[m(M::Retention)]);
        if (k == DivisionKind::Protection && ag.can[idx(Capability::Protective)]) x += 0.6;
        return x <= 0 ? 0.0 : x / (0.8 + x);
    };

    add(Plan::HoldCourse, 0, 0, 0, 0, {{M::Stability, 0.02}}, "keeps the present course");
    for (int k = 1; k < kDivisionKinds; ++k) {
        const DivisionKind kind = static_cast<DivisionKind>(k);
        const DivisionFacts& f = facts(kind);
        bool present = false, lately = false;
        for (const auto& d : e.divisions) {
            present |= d.agency == ag.id && d.kind == kind && d.status != DivisionStatus::Dissolved;
            lately |= d.agency == ag.id && d.kind == kind && d.dissolved > 0 && w.now - d.dissolved < 540 * kDay;
        }
        if (present || lately || !eligible(ag, kind) || spare < f.minimum) continue;
        const double want = wanted(kind), burden = f.minimum * f.overhead / month;
        const double conduct = kind == DivisionKind::ProfessionalStandards ? 0.16 : 0,
                     train = kind == DivisionKind::TrainingRecruitment ? 0.14 : 0.02;
        const double field = conduct > 0 || train > 0.1 ? 0 : 0.2 * want;
        add(Plan::CreateDivision, k, 0.45 * f.setup, 0.25 + 0.5 * f.difficulty, 0.5,
            {{M::Outcomes, field},
             {M::CivilianSafety, 0.6 * field},
             {M::Conduct, conduct * want},
             {M::Training, train * want},
             {M::Retention, train > 0.1 ? 0.08 * want : 0},
             {M::Availability, -0.5 * f.minimum / n},
             {M::BudgetUse, -1.5 * burden},
             {M::Stability, -0.05}},
            std::string("founds a new division: ") + f.title);
    }
    for (Id id : own) {
        const Division& d = at(e.divisions, id);
        if (d.kind == DivisionKind::GeneralPatrol || w.now - d.founded < 240 * kDay) {
            if (d.kind != DivisionKind::GeneralPatrol) continue;
        }
        const DivisionFacts& f = facts(d.kind);
        const double want = wanted(d.kind), strength = std::max(1, sizeOf(d.members));
        if (d.kind != DivisionKind::GeneralPatrol) {
            const double saving = strength * f.overhead / month;
            const bool conduct = d.kind == DivisionKind::ProfessionalStandards;
            // A unit that is seldom needed, or never became ready, is hard to defend once money is short.
            const double strain = clamp01(1 - ag.balance / month), idle = (1 - want) * (1.2 - d.readiness);
            const bool settled = w.now - d.founded > 300 * kDay || d.founded == 0;
            if (settled)
                add(Plan::DissolveDivision, id, 0, 0.3, 0.9,
                    {{M::BudgetUse, 2.2 * saving + 0.02 + (0.05 + 0.3 * strain) * idle},
                     {M::Availability, 0.35 * strength / n},
                     {M::Outcomes, -0.22 * want},
                     {M::CivilianSafety, -0.12 * want},
                     {M::Conduct, conduct ? -0.1 : 0},
                     {M::Stability, -0.09},
                     {M::Morale, -0.03}},
                    "dissolves " + d.name + " and returns its members to general duty");
            const double load = want - 0.045 * strength;
            if (spare >= 2 && load > 0)
                add(Plan::ExpandDivision, id, 9000 + 2500 * f.difficulty, 0.15, 0.15,
                    {{M::Outcomes, 0.16 * load},
                     {M::CivilianSafety, 0.08 * load},
                     {M::Availability, -0.4 / n},
                     {M::BudgetUse, -2 * f.overhead / month}},
                    "adds posts to " + d.name);
            if (sizeOf(d.members) > f.minimum + 1)
                add(Plan::ReduceDivision, id, 0, 0.1, 0.35,
                    {{M::Availability, 0.8 / n},
                     {M::BudgetUse, 3 * f.overhead / month},
                     {M::Outcomes, -0.08 * want},
                     {M::Stability, -0.02}},
                    "moves posts from " + d.name + " to general duty");
        }
        if (d.commander != kNo && w.now - d.founded > 150 * kDay) {
            // Commanders are judged by results, coloured by the relationship.
            const double poor = 0.55 - d.readiness +
                                0.25 * (d.failures > 0 ? static_cast<double>(d.failures) / std::max(1, d.calls) : 0) -
                                0.18 * trust(chief, d.commander);
            const bool fresh =
                !official(d.commander).memories.empty() &&
                std::any_of(official(d.commander).memories.begin(), official(d.commander).memories.end(),
                            [&](const Memory& x) { return x.kind == "given_command" && w.now - x.t < 200 * kDay; });
            if (poor > 0.08 && !fresh)
                add(Plan::ReplaceCommander, id, 4000, 0.3, 0.3,
                    {{M::Availability, 0.25 * poor},
                     {M::Training, 0.12 * poor},
                     {M::Outcomes, 0.15 * poor},
                     {M::Stability, -0.035}},
                    "replaces the commander of " + d.name);
        }
    }
    for (int k = 1; k < sizeOf(ag.positions); ++k) {
        const Id o = at(ag.positions, k).holder;
        if (o == kNo || w.now - at(ag.positions, k).since < 270 * kDay) continue;
        const double doubt = 0.5 - 0.5 * competence(o) - 0.35 * trust(chief, o) +
                             0.2 * std::max(0.0, profile(o).ambition - 0.6) * (1 - self.stability) + r.normal(0, 0.05);
        const double share = weight(at(ag.positions, k));
        if (doubt > 0.2)
            add(Plan::ReplaceDeputy, k, 12000, 0.4, 0.4,
                {{M::Availability, 0.1 * doubt * share},
                 {M::Stability, -0.05 * share},
                 {M::Morale, -0.02 * share},
                 {M::Outcomes, 0.08 * doubt * share}},
                "replaces the " + at(ag.positions, k).title);
    }
    const double vacancy = clamp01(1 - n / ag.authorisedStrength);
    if (vacancy > 0.03 && i.recruitPush == 0) {
        int focus = 0;
        double gap = 0;
        for (Id d : own)
            if (const double g = 1 - static_cast<double>(sizeOf(at(e.divisions, d).members)) / at(e.divisions, d).establishment;
                g > gap)
                gap = g, focus = static_cast<int>(at(e.divisions, d).kind);
        add(Plan::RecruitmentDrive, focus, 900 * vacancy * ag.authorisedStrength + 6000, 0.1, 0.05,
            {{M::Retention, 0.12 + vacancy}, {M::Availability, 0.6 * vacancy}, {M::BudgetUse, -0.04}},
            std::string("opens a recruitment drive with priority for ") + facts(static_cast<DivisionKind>(focus)).title);
    }
    if (i.trainingStandard < 0.9)
        add(Plan::RaiseTraining, 0, 0, 0.1, 0.1,
            {{M::Training, 0.09}, {M::Conduct, 0.03}, {M::Outcomes, 0.03}, {M::BudgetUse, -0.05}, {M::Morale, -0.01}},
            "raises the training standard for every division");
    if (i.trainingStandard > 0.25)
        add(Plan::LowerTraining, 0, 0, 0.2, 0.05, {{M::Training, -0.08}, {M::BudgetUse, 0.05}, {M::Availability, 0.03}},
            "relaxes training requirements to free duty time");
    const auto fund = [&](Plan p, Account a, std::initializer_list<std::pair<Measure, double>> effect, const char* text) {
        if (i.split[static_cast<size_t>(a)] < 0.6) add(p, static_cast<int>(a), 0, 0.05, 0.05, effect, text);
    };
    fund(Plan::FundMaintenance, Account::Maintenance, {{M::Equipment, 0.06}, {M::BudgetUse, 0.03}, {M::Training, -0.01}},
         "moves money to maintenance and planned replacement");
    fund(Plan::FundEquipment, Account::Equipment,
         {{M::Equipment, 0.05 + 0.25 * i.shortage}, {M::Outcomes, 0.02}, {M::Morale, -0.01}}, "moves money to new equipment");
    fund(Plan::FundWelfare, Account::Welfare, {{M::Morale, 0.07}, {M::Retention, 0.05}, {M::Equipment, -0.01}},
         "moves money to staff welfare");
    if (ag.balance < 0.8 * month)
        add(Plan::CutCosts, 0, 0, 0.15, 0.3,
            {{M::BudgetUse, 0.18}, {M::Morale, -0.05}, {M::Training, -0.04}, {M::Equipment, -0.03}},
            "orders savings across the agency");
    add(Plan::IntegrityAudit, 0, 14000, 0.25, 0.25, {{M::Conduct, 0.09}, {M::Confidence, 0.02}, {M::Morale, -0.03}},
        "orders an integrity audit");
    if (i.successor == kNo || !official(i.successor).available)
        add(Plan::MentorSuccessor, 0, 5000, 0.1 + 0.5 * (1 - self.stability) * self.ambition, 0,
            {{M::Stability, 0.06}, {M::Retention, 0.02}, {M::Training, 0.02}}, "chooses and prepares a successor");
    int distant = kNo;
    for (Id k = 0; k < sizeOf(ag.cooperation); ++k)
        if (k != ag.id && (distant == kNo || at(ag.cooperation, k) < at(ag.cooperation, distant))) distant = k;
    if (distant != kNo)
        add(Plan::BuildCooperation, distant, 2500, 0.05, 0, {{M::Cooperation, 0.08}, {M::Outcomes, 0.02}},
            "opens regular talks with the " + at(w.agencies, distant).shortName);
    bool waiting = false;
    for (const auto& c : e.concerns) waiting |= c.agency == ag.id && (c.open || w.now - c.t < 120 * kDay);
    if (!waiting) {
        int policy = -1;
        double most = 0.12;
        for (int k = 0; k < kPolicyCount; ++k)
            if (const double x = std::abs(at(person.preferences, k) - at(ag.directive, k)); x > most) most = x, policy = k;
        if (policy >= 0)
            add(Plan::RecommendPolicy, policy, 0, 0.1, 0, {{M::Confidence, 0.03 + 0.05 * most}, {M::Stability, 0.01}},
                std::string("advises the Director on ") + words(kPolicyNames[policy]));
    }
    for (Id id : own)
        if (facts(at(e.divisions, id).kind).selective && at(e.divisions, id).equipment < 0.86)
            add(Plan::SpecialistEquipment, id, 2600.0 * std::max(3, sizeOf(at(e.divisions, id).members)), 0.25, 0.05,
                {{M::Equipment, 0.05}, {M::Outcomes, 0.05}, {M::BudgetUse, -0.03}},
                "buys advanced equipment for " + at(e.divisions, id).name);

    // Bounded planning: value of the step itself plus a discounted best follow-up on the state expected after it.
    const double free = ag.balance - 0.35 * month;
    const double thrift = 0.4 * school.thrift + 0.6 * self.finance;
    for (Outlook& o : options) {
        double x = 0.09 * affinity(self.philosophy, o.plan) + at(self.learned, static_cast<Id>(o.plan));
        x -= 0.09 * thrift * o.cost / (0.3 * month);
        x -= 0.10 * (1 - self.risk) * o.risk;
        x -= 0.07 * o.upheaval * (1 - at(i.ethos, static_cast<Id>(Philosophy::Reformer))) * (1.3 - self.adaptability) *
             (1.2 - 0.6 * school.change); // inertia
        int recent = 0;
        for (size_t k = e.decisions.size(); k-- > 0 && w.now - e.decisions[k].t < 200 * kDay;)
            recent += e.decisions[k].agency == ag.id && e.decisions[k].plan == o.plan;
        o.extra = x - 0.05 * recent + r.normal(0, 0.008 + 0.02 * person.stress);
    }
    const auto value = [&](const Outlook& o, const Scores& state) {
        double x = o.extra;
        for (size_t k = 0; k < state.size(); ++k) x += 3.2 * school.weights[k] / 12 * needFor(state[k]) * o.effect[k] * 6;
        return x;
    };
    size_t best = 0, second = 0;
    double top = -1e9, next = -1e9;
    for (size_t k = 0; k < options.size(); ++k) {
        Scores after = seen;
        for (size_t q = 0; q < after.size(); ++q) after[q] = clamp01(after[q] + options[k].effect[q]);
        double follow = 0;
        for (size_t q = 0; q < options.size(); ++q)
            if (options[q].plan != options[k].plan) follow = std::max(follow, value(options[q], after));
        const double x = value(options[k], seen) + kLookAhead * self.strategy * follow;
        if (x > top)
            next = top, second = best, top = x, best = k;
        else if (x > next)
            next = x, second = k;
    }

    // A plan already being saved for goes ahead as soon as there is money, unless it has gone out of reach.
    if (i.goal >= 0) {
        for (size_t k = 0; k < options.size(); ++k)
            if (static_cast<int>(options[k].plan) == i.goal && options[k].detail == i.goalDetail && options[k].cost <= free)
                second = best, best = k;
        if (++i.goalMonths > 7) i.goal = -1;
    }
    if (options[best].cost > std::max(0.0, free)) {
        if (i.goal < 0) {
            i.goal = static_cast<int>(options[best].plan);
            i.goalDetail = options[best].detail;
            i.goalMonths = 0;
        }
        // Meanwhile the best step that costs nothing.
        size_t cheap = 0;
        double x = -1e9;
        for (size_t k = 0; k < options.size(); ++k)
            if (options[k].cost <= std::max(0.0, free) && value(options[k], seen) > x) x = value(options[k], seen), cheap = k;
        second = best;
        best = cheap;
    }
    const Outlook chosen = options[best];
    if (static_cast<int>(chosen.plan) == i.goal && chosen.detail == i.goalDetail) i.goal = -1;
    double expected = 0, weights = 0;
    for (size_t k = 0; k < seen.size(); ++k) expected += school.weights[k] * chosen.effect[k], weights += school.weights[k];
    const Measure worry = weakest(seen);
    std::string why =
        "sees " + words(kMeasureNames[static_cast<int>(worry)]) + " as the weakest point (" + band(seen[m(worry)]) + ")";
    if (second != best) why += "; also considered: " + options[second].text;
    if (i.goal >= 0) why += "; saving for: " + words(kPlanNames[i.goal]);
    if (chosen.cost > 0) ag.balance -= chosen.cost;
    s.log(LogCategory::Leadership,
          chosen.plan == Plan::HoldCourse ? 0
          : chosen.upheaval >= 0.5        ? 1
                                          : 0,
          person.name + " (" + ag.shortName + ") " + chosen.text + ".", ag.id);
    Decision d;
    d.t = w.now;
    d.agency = ag.id;
    d.official = chief;
    d.plan = chosen.plan;
    d.text = chosen.text;
    d.why = why;
    d.before = index(chief, i.scores);
    d.expected = expected / weights;
    e.decisions.push_back(std::move(d));
    if (e.decisions.size() > kDecisions) e.decisions.erase(e.decisions.begin(), e.decisions.begin() + 100);
    carryOut(ag, chosen.plan, chosen.detail, why, expected / weights); // may add officials: no references above survive this
}

void Establishment::carryOut(Agency& ag, Plan plan, int detail, const std::string&, double) {
    Institution& i = institution(ag);
    const Id chief = ag.positions[0].holder;
    const double lead = official(chief).leadership; // how far a decision reaches into the organisation
    const auto shift = [&](Account a, double x) {
        double& own = i.split[static_cast<size_t>(a)];
        const double rest = 1 - own, more = std::min(0.65, own + x);
        for (double& v : i.split) v *= (1 - more) / rest;
        own = more;
    };
    const auto everybody = [&](double morale) {
        for (auto& p : w.people)
            if (p.agency == ag.id && p.status < PersonStatus::Retired) p.morale = clamp01(p.morale + morale);
    };
    switch (plan) {
    case Plan::CreateDivision: {
        const Id d = createDivision(ag, static_cast<DivisionKind>(detail), false);
        i.stability = clamp01(i.stability - 0.04);
        if (const Id c = commanderFor(ag, at(e.divisions, d)); c != kNo) appointCommander(at(e.divisions, d), c);
        draft(at(e.divisions, d), at(e.divisions, d).establishment - sizeOf(at(e.divisions, d).members));
        shareVehicles(ag);
        if (const int kind = vehicleFor(static_cast<DivisionKind>(detail), modern());
            modern() && kind >= static_cast<int>(VehicleKind::SupportVan) &&
            !owns(ag, kind)) { // the work needs a vehicle of its own
            const double price = vehiclePrice(static_cast<VehicleKind>(kind));
            ag.balance -= price, ag.spentFleet += price;
            s.schedule(w.now + 60 * kDay, EventType::VehicleDelivery, ag.id, kind);
        }
        break;
    }
    case Plan::DissolveDivision:
        dissolveDivision(at(e.divisions, detail), "decided by " + official(chief).name);
        i.stability = clamp01(i.stability - 0.07);
        everybody(-0.012);
        break;
    case Plan::ExpandDivision: {
        Division& d = at(e.divisions, detail);
        d.establishment += 2;
        note(d, "two posts added");
        draft(d, 2);
        break;
    }
    case Plan::ReduceDivision: {
        Division& d = at(e.divisions, detail);
        d.establishment = std::max(facts(d.kind).minimum, d.establishment - 2);
        note(d, "posts moved to general duty");
        std::vector<Id> going;
        for (size_t k = d.members.size(); k-- > 0 && sizeOf(d.members) - sizeOf(going) > d.establishment;)
            if (at(w.people, d.members[k]).official == kNone) going.push_back(d.members[k]);
        Id base = kNo;
        for (Id x : divisionsOf(ag.id))
            if (at(e.divisions, x).kind == DivisionKind::GeneralPatrol) base = x;
        for (Id p : going) join(base, p);
        i.stability = clamp01(i.stability - 0.015);
        break;
    }
    case Plan::ReplaceCommander: {
        const Id old = at(e.divisions, detail).commander;
        const Id c = commanderFor(ag, at(e.divisions, detail)); // the present commander is busy and so not considered
        if (old == kNo || c == kNo) break;
        Division& d = at(e.divisions, detail);
        note(d, official(old).name + " is relieved of command");
        official(old).career.push_back(stamp() + "relieved of the command of " + d.name);
        s.remember(official(old), "relieved_of_command", -0.6, 0.8);
        shiftTrust(old, chief, -0.4);
        profile(old).grievance = clamp01(profile(old).grievance + 0.3);
        appointCommander(d, c);
        i.stability = clamp01(i.stability - 0.02);
        break;
    }
    case Plan::ReplaceDeputy: {
        const Id old = at(ag.positions, detail).holder;
        if (old == kNo) break;
        s.vacate(ag, detail, "moved aside by the chief");
        shiftTrust(old, chief, -0.45);
        profile(old).grievance = clamp01(profile(old).grievance + 0.3);
        // A deputy moved aside may leave altogether.
        if (e.plans.chance(0.25 + 0.4 * profile(old).ambition)) letGo(old, "moved aside");
        if (const Id next = chooseHolder(ag, detail); next != kNo) s.appoint(ag, detail, next, false);
        i.stability = clamp01(i.stability - 0.03 * weight(at(ag.positions, detail)));
        break;
    }
    case Plan::RecruitmentDrive:
        i.recruitPush = 4;
        i.recruitFocus = detail;
        break;
    case Plan::RaiseTraining:
        i.trainingStandard = std::min(1.0, i.trainingStandard + 0.08 + 0.06 * lead);
        shift(Account::Training, 0.04);
        break;
    case Plan::LowerTraining:
        i.trainingStandard = std::max(0.1, i.trainingStandard - 0.12);
        shift(Account::Training, -0.04);
        break;
    case Plan::FundMaintenance:
        shift(Account::Maintenance, 0.08);
        break;
    case Plan::FundEquipment:
        shift(Account::Equipment, 0.08);
        break;
    case Plan::FundWelfare:
        shift(Account::Welfare, 0.08);
        break;
    case Plan::CutCosts:
        for (int a = 0; a < kAccounts; ++a) {
            double& fund = at(i.funds, a);
            const double committed = a == static_cast<int>(Account::Equipment) ? equipmentCommitments(e, ag.id) : 0;
            const double back = std::max(0.0, fund - committed) * 0.4;
            fund -= back;
            ag.balance += back;
        }
        i.trainingStandard = std::max(0.1, i.trainingStandard - 0.05);
        everybody(-0.03 * (1.3 - lead));
        break;
    case Plan::IntegrityAudit: {
        ag.culture = clamp01(ag.culture + (0.015 + 0.025 * official(chief).integrity) * (0.6 + 0.6 * lead));
        everybody(-0.012);
        // An honest audit also looks upward: a deputy who favours a supplier is found out.
        const int post = resourcesPost(ag);
        const Id buyer = post < 0 ? kNo : at(ag.positions, post).holder;
        if (buyer != kNo && official(buyer).integrity < 0.6 && e.plans.chance(official(chief).integrity * 0.6)) {
            openCase("procurement_irregularity", ag.id, official(buyer).person, 0.5, 0.7,
                     "An audit finds that " + official(buyer).name + " favoured one supplier.");
            s.vacate(ag, post, "under review after an audit");
        }
        break;
    }
    case Plan::MentorSuccessor: {
        // Chosen for promise; an insecure or self-interested chief prefers somebody harmless.
        Id best = kNo;
        double score = -1e9;
        for (Id k = 0; k < sizeOf(w.officials); ++k) {
            const Official& o = official(k);
            if (k == chief || !o.available || o.agency != ag.id || o.person == kNo ||
                at(w.people, o.person).status != PersonStatus::Active)
                continue;
            const double threat = (1 - official(chief).integrity + 1 - profile(chief).stability) * 0.4 * profile(k).ambition;
            const double x = competence(k) + 0.25 * trust(chief, k) - threat + e.plans.normal(0, 0.04);
            if (x > score) score = x, best = k;
        }
        if (best == kNo) break;
        i.successor = best;
        profile(best).mentor = chief;
        shiftTrust(best, chief, 0.35);
        shiftTrust(chief, best, 0.25);
        official(best).career.push_back(stamp() + "prepared for succession by " + official(chief).name);
        break;
    }
    case Plan::BuildCooperation: {
        const Id other = at(w.agencies, detail).positions[0].holder;
        const double warmth =
            0.03 + 0.05 * official(chief).communication + 0.04 * profile(chief).politics + 0.03 * trust(chief, other);
        at(ag.cooperation, detail) = at(at(w.agencies, detail).cooperation, ag.id) =
            clamp01(at(ag.cooperation, detail) + std::max(0.0, warmth));
        if (other != kNo) shiftTrust(chief, other, 0.05), shiftTrust(other, chief, 0.05);
        break;
    }
    case Plan::RecommendPolicy: {
        const double want = at(official(chief).preferences, detail);
        raise(ag, ConcernKind::PolicyAdvice, detail, want,
              "recommends " + std::string(want > at(ag.directive, detail) ? "more" : "less") + " emphasis on " +
                  words(kPolicyNames[detail]) + ".");
        break;
    }
    case Plan::SpecialistEquipment: {
        // Advanced models for a specialist division, ordered at once from the general budget.
        const Division& d = at(e.divisions, detail);
        const int post = resourcesPost(ag);
        const Id buyer = post >= 0 && at(ag.positions, post).holder != kNo ? at(ag.positions, post).holder : chief;
        double lowest = 2;
        Category pick = Category::SpecialistArmour;
        for (const auto& n : loadout(d.kind, i.armed, modern())) {
            double have = 0;
            int count = 0;
            for (Id p : d.members)
                for (Id k : member(p).items)
                    if (at(e.models, at(e.items, k).model).category == n.category)
                        have += at(e.items, k).condition * at(e.models, at(e.items, k).model).quality, ++count;
            const double q = count ? have / count : 0;
            if (q < lowest && carry(n.category).priority < 8) lowest = q, pick = n.category;
        }
        int model = -1;
        for (int k = 0; k < sizeOf(e.models); ++k)
            if (at(e.models, k).category == pick && (model < 0 || at(e.models, k).quality > at(e.models, model).quality))
                model = k;
        if (model < 0) break;
        Order o;
        o.id = sizeOf(e.orders);
        o.agency = ag.id;
        o.division = d.id;
        o.proposer = d.commander == kNo ? buyer : d.commander;
        o.approver = chief;
        o.model = model;
        o.supplier = chooseSupplier(buyer);
        o.unitPrice = at(e.models, model).cost * at(e.suppliers, o.supplier).price;
        const double budget = 2600.0 * std::max(3, sizeOf(d.members));
        o.quantity = std::max(1, static_cast<int>(budget / o.unitPrice));
        o.paid = std::min(budget, o.unitPrice * o.quantity); // already taken from the balance
        o.status = OrderStatus::Ordered;
        o.proposed = w.now;
        o.due = w.now + static_cast<SimTime>(at(e.suppliers, o.supplier).leadDays * 1.2) * kDay;
        o.reason = "advanced equipment for " + d.name;
        e.orders.push_back(std::move(o));
        break;
    }
    default:
        i.stability = clamp01(i.stability + 0.005);
        break;
    }
    if (plan != Plan::RecruitmentDrive && i.recruitPush == 0) i.recruitFocus = -1;
}

void Establishment::lookBack(Agency& ag) {
    const Scores& now = institution(ag).scores;
    for (auto& d : e.decisions) {
        if (d.reviewed || d.agency != ag.id || w.now - d.t < kReviewAfter) continue;
        d.reviewed = true;
        d.after = index(d.official, now);
        if (d.official != ag.positions[0].holder) continue; // the author has gone; nobody learns from it
        Profile& p = profile(d.official);
        // Officials credit or blame the plan for what happened since, rightly or not. Adaptable ones revise their views faster.
        const double surprise = std::clamp((d.after - d.before) * 2.5, -0.12, 0.12);
        double& lesson = at(p.learned, static_cast<Id>(d.plan));
        lesson = std::clamp(lesson * 0.96 + surprise * (0.2 + 0.6 * p.adaptability), -0.15, 0.15);
        if (d.plan != Plan::HoldCourse && std::abs(d.after - d.before) > 0.015)
            s.remember(official(d.official), d.after > d.before ? "plan_worked" : "plan_failed", d.after > d.before ? 0.3 : -0.35,
                       0.5);
    }
}

void Establishment::mentoring(Agency& ag) {
    Institution& i = institution(ag);
    const Id chief = ag.positions[0].holder;
    if (i.successor == kNo || chief == kNo) return;
    if (!official(i.successor).available || official(i.successor).agency != ag.id || i.successor == chief) {
        i.successor = kNo;
        return;
    }
    if (profile(i.successor).mentor != chief) return;
    // The successor learns the mentor's best subjects, not the weak ones.
    for (int k = 0; k < kCompetences; ++k) {
        const Attribute a = static_cast<Attribute>(k);
        const double gap = attribute(a, chief) - attribute(a, i.successor);
        if (gap > 0.05 && a != Attribute::Integrity) attribute(a, i.successor) += 0.025 * gap * official(chief).leadership;
    }
}

void Establishment::raise(Agency& ag, ConcernKind kind, int policy, double suggested, const std::string& text) {
    Concern c;
    c.id = sizeOf(e.concerns);
    c.agency = ag.id;
    c.official = ag.positions[0].holder;
    c.kind = kind;
    c.policy = policy;
    c.suggested = clamp01(suggested);
    c.t = w.now;
    c.text = official(c.official).name + " " + text;
    s.log(LogCategory::Leadership, kind == ConcernKind::LegalObjection || kind == ConcernKind::Reassignment ? 2 : 1,
          ag.shortName + ": " + c.text, ag.id);
    e.concerns.push_back(std::move(c));
}

void Establishment::dissent(Agency& ag) {
    const Id chief = ag.positions[0].holder;
    if (chief == kNo) return;
    Official& o = official(chief);
    Profile& p = profile(chief);
    Institution& i = institution(ag);
    Rng& r = e.plans;
    double gap = 0;
    int policy = 0;
    for (int k = 0; k < kPolicyCount; ++k)
        if (const double x = std::abs(at(ag.directive, k) - at(o.preferences, k)); x > gap) gap = x, policy = k;
    const double poverty = clamp01(0.5 - i.scores[m(Measure::BudgetUse)]);
    const double strain =
        0.42 * (1 - o.directorTrust) + 0.35 * gap + 0.3 * o.stress * (1.2 - p.stability) + 0.4 * poverty - 0.25 * o.loyalty;
    p.grievance = clamp01(lerp(p.grievance, clamp01(strain), 0.14));

    bool open = false, contested = false;
    for (const auto& c : e.concerns) {
        if (c.agency != ag.id) continue;
        open |= c.open;
        contested |= c.kind == ConcernKind::LegalObjection && w.now - c.t < 200 * kDay;
    }
    // A directive that would hollow out conduct or openness is challenged on principle, through the independent legal reviewer.
    if (!contested)
        for (Policy k : {Policy::ForceRestraint, Policy::Transparency})
            if (ag.directive[idx(k)] < kFloor && o.integrity > 0.6) {
                raise(ag, ConcernKind::LegalObjection, static_cast<int>(k), 0.35,
                      "files a formal legal objection to the directive on " + words(kPolicyNames[idx(k)]) +
                          ". An independent reviewer will rule within three weeks.");
                return;
            }
    if (!open && r.chance(0.5)) {
        if (poverty > 0.12)
            raise(ag, ConcernKind::BudgetConcern, -1, 0, "warns that the budget no longer covers the agency's duties.");
        else if (gap > 0.32 && r.chance(0.35 + 0.5 * p.politics - 0.3 * o.loyalty))
            raise(ag, ConcernKind::PolicyObjection, policy, 0.5 * (at(ag.directive, policy) + at(o.preferences, policy)),
                  "disagrees with the directive on " + words(kPolicyNames[policy]) + " and asks for a middle way.");
        else if (p.grievance > 0.5 && p.ambition > 0.45)
            raise(ag, ConcernKind::Reassignment, -1, 0, "asks to be reassigned.");
    }
    // Leaving is the last resort. Good people also receive offers.
    const double leaves = std::max(0.0, p.grievance - 0.48) * 0.55 + (o.directorTrust < 0.12 ? 0.08 : 0) + 0.004 * p.ambition;
    const double u = r.uniform();
    if (u < leaves && w.now - ag.positions[0].since > 60 * kDay) {
        const bool offer = p.grievance < 0.48;
        s.vacate(ag, 0, offer ? "accepted a post elsewhere" : "resigned after disagreements with the Director");
        letGo(chief, offer ? "a post elsewhere" : "resignation");
        return;
    }
    // Deputies and commanders who feel wronged leave as well.
    for (Id k = 0; k < sizeOf(w.officials); ++k) {
        if (!official(k).available || official(k).agency != ag.id || k == chief || official(k).person == kNo) continue;
        Profile& q = profile(k);
        const double v = r.uniform();
        if (q.grievance > 0.45 && v < 0.25 * (q.grievance - 0.35)) {
            for (int x = 1; x < sizeOf(ag.positions); ++x)
                if (at(ag.positions, x).holder == k) s.vacate(ag, x, "resigned");
            s.log(LogCategory::Leadership, 1,
                  official(k).name + " leaves the " + ag.shortName + " after a dispute with its leadership.", ag.id);
            letGo(k, "dispute with the leadership");
        }
        q.grievance *= 0.9;
    }
}

std::string Establishment::answer(Concern& c, bool accept, const std::string& by) {
    if (!c.open) return "that concern is already settled";
    if (c.kind == ConcernKind::LegalObjection && by == "the Director" && !accept)
        return "a legal objection can be accepted, but only the independent reviewer can reject it";
    c.open = false;
    c.outcome = (accept ? "accepted by " : "rejected by ") + by;
    Agency& ag = at(w.agencies, c.agency);
    Official& o = official(c.official);
    Profile& p = profile(c.official);
    if (accept) {
        if (c.policy >= 0) at(ag.directive, c.policy) = c.suggested;
        if (c.kind == ConcernKind::BudgetConcern) {
            // Accepting means a one-off grant from the shared envelope, carried by the other agencies.
            const double grant = income(ag) * 0.35;
            const double others = 1 - ag.budgetShare;
            for (auto& x : w.agencies)
                if (x.id != ag.id && others > 1e-9) x.balance -= grant * x.budgetShare / others;
            if (w.agencies.size() > 1) ag.balance += grant;
        }
        p.grievance *= 0.7;
        o.directorTrust = clamp01(o.directorTrust + 0.07);
        s.remember(o, "was_heard", 0.35, 0.5);
        if (c.kind == ConcernKind::Reassignment && ag.positions[0].holder == c.official) {
            s.vacate(ag, 0, "reassigned at their own request");
            p.grievance = 0.1;
        }
    } else {
        ++p.overruled;
        p.grievance = clamp01(p.grievance + 0.14 * (1.4 - o.loyalty));
        o.directorTrust = clamp01(o.directorTrust - 0.05);
        s.remember(o, "was_overruled", -0.35, 0.5);
    }
    s.log(LogCategory::Director, 1, ag.shortName + ": " + c.text + " The matter is " + c.outcome + ".", ag.id);
    return {};
}

void Establishment::concernsDay() {
    for (Id k = 0; k < sizeOf(e.concerns); ++k) {
        Concern& c = at(e.concerns, k);
        if (!c.open) continue;
        const SimTime age = w.now - c.t;
        if (at(w.agencies, c.agency).positions[0].holder != c.official) {
            c.open = false;
            c.outcome = "lapsed: the author has left the post";
        } else if (c.kind == ConcernKind::LegalObjection && age > 20 * kDay) {
            // The reviewer applies the Metropolitan Security Act, not the Director's or the chief's opinion.
            const bool unlawful = at(at(w.agencies, c.agency).directive, c.policy) < kFloor;
            if (unlawful) {
                answer(c, true, "the independent legal reviewer");
            } else {
                c.open = false;
                c.outcome = "settled: the directive was changed";
            }
        } else if (age > 45 * kDay) {
            c.open = false;
            c.outcome = "unanswered";
            Profile& p = profile(c.official);
            p.grievance = clamp01(p.grievance + (c.kind == ConcernKind::PolicyAdvice ? 0.01 : 0.04));
        }
    }
}

} // namespace metro::est
