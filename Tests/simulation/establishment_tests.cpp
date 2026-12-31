// SPDX-License-Identifier: Apache-2.0
// Tests of the security establishment. Usage: metrosim_establishment_tests <data folder> <saves folder> [group].
#include "Establishment/Establishment.h"
#include "Establishment/View.h"
#include "Physics/Encounter.h"
#include "World/View.h"

#include <array>
#include <cmath>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <thread>

using namespace metro;
using namespace metro::est;

namespace {

std::atomic<int> failures = 0, checks = 0;
std::string dataFolder, savesFolder;
#define CHECK(cond)                                                                                                              \
    do {                                                                                                                         \
        ++checks;                                                                                                                \
        if (!(cond)) ++failures, std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);                                 \
    } while (0)

std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
Scenario scenario(const char* name = "prototype_district.json") {
    Scenario s;
    const std::string problem = loadScenario(slurp(dataFolder + "/" + name), slurp(dataFolder + "/incident_types.json"), s);
    if (!problem.empty()) std::printf("  %s\n", problem.c_str());
    CHECK(problem.empty());
    s.civilians = 60; // the public is not what these tests look at
    return s;
}
/// Runs independent simulations on separate threads. Each writes only to its own slot, so results do not depend on timing.
void parallel(int count, const std::function<void(int)>& run) {
    constexpr int kThreads = 4;
    std::vector<std::thread> pool;
    for (int t = 0; t < kThreads; ++t)
        pool.emplace_back([&, t] {
            for (int i = t; i < count; i += kThreads) run(i);
        });
    for (auto& t : pool) t.join();
}
Command order(Directive d, Id a = kNone, Id b = kNone, Id c = kNone, double x = 0) {
    return {0, static_cast<CommandType>(static_cast<int>(d)), a, b, c, x};
}
Command core(CommandType t, Id a = kNone, Id b = kNone, Id c = kNone, double x = 0) { return {0, t, a, b, c, x}; }
/// A chief whose abilities are all `level`, for comparisons in which only that differs.
void describe(Scenario& s, const char* philosophy, double level, double integrity) {
    AgencyDef& a = s.agencies[0];
    a.chiefPhilosophy = philosophy;
    for (int i = 0; i < kCompetences; ++i) a.chiefAttributes[kAttributeNames[i]] = level;
    a.chiefAttributes["integrity"] = integrity;
    a.chiefAttributes["personal_ambition"] = 0.4;
    a.chiefAttributes["institutional_loyalty"] = 0.7;
}
/// Whatever happens, the bookkeeping of divisions and equipment must agree with itself.
void consistent(const Simulation& s) {
    const State& e = s.w.establishment;
    for (Id p = 0; p < sizeOf(e.members); ++p) {
        const Member& m = at(e.members, p);
        CHECK(m.health > 0 && m.health <= 1 && m.qualification >= 0 && m.qualification <= 1);
        if (m.division != kNo) {
            const Division& d = at(e.divisions, m.division);
            CHECK(std::count(d.members.begin(), d.members.end(), p) == 1);
            CHECK(d.agency == at(s.w.people, p).agency || at(s.w.people, p).status >= PersonStatus::Retired);
        }
        for (Id i : m.items) CHECK(at(e.items, i).person == p && at(e.items, i).status == ItemStatus::InService);
    }
    for (const auto& d : e.divisions) {
        CHECK(d.readiness >= 0 && d.readiness <= 1);
        if (d.status == DivisionStatus::Dissolved) CHECK(d.members.empty() && d.commander == kNo && d.vehicles.empty());
        for (Id p : d.members) CHECK(at(e.members, p).division == d.id);
    }
    for (const auto& i : e.items) {
        CHECK(i.condition <= 1);
        if (i.status == ItemStatus::InService) CHECK(i.person != kNo);
        if (i.replaces != kNo)
            CHECK(
                (at(e.items, i.replaces).status == ItemStatus::Retired || at(e.items, i.replaces).status == ItemStatus::Missing));
    }
    for (const auto& i : e.agencies) {
        double split = 0;
        for (double x : i.split) split += x;
        CHECK(std::abs(split - 1) < 1e-6);
        for (double x : i.scores) CHECK(x >= 0 && x <= 1);
        int serving = 0;
        for (const auto& t : i.chiefs) serving += t.to < 0;
        CHECK(serving <= 1);
    }
}

void officials() {
    Simulation s;
    CHECK(s.create(scenario("metropolitan_region.json"), 4).empty());
    Establishment tool(s);
    CHECK(s.w.officials.size() == s.w.establishment.profiles.size() && s.w.officials.size() > 60);
    // Nobody dominates: every official is beaten by somebody on several abilities, and everybody has strengths and weaknesses.
    double low = 1, high = 0;
    for (Id a = 0; a < sizeOf(s.w.officials); ++a) {
        low = std::min(low, tool.competence(a)), high = std::max(high, tool.competence(a));
        int best = 0, strong = 0, weak = 0;
        for (int k = 0; k < kCompetences; ++k) {
            const double mine = tool.attribute(static_cast<Attribute>(k), a);
            bool top = true;
            for (Id b = 0; b < sizeOf(s.w.officials); ++b) top &= mine >= tool.attribute(static_cast<Attribute>(k), b);
            best += top;
            strong += mine > tool.competence(a) + 0.1, weak += mine < tool.competence(a) - 0.1;
        }
        CHECK(best <= 3 && strong >= 1 && weak >= 1);
    }
    CHECK(high - low < 0.3);
    std::set<Philosophy> schools;
    for (const auto& p : s.w.establishment.profiles) {
        schools.insert(p.philosophy);
        CHECK(!p.education.empty() && p.employment.size() >= 2 && p.salary > 60000 && !p.proposal.empty() &&
              !p.aspiration.empty());
    }
    CHECK(schools.size() == kPhilosophies);
    // A transfer from general funds into an agency account is not expenditure.
    s.w.agencies[0].balance = -100;
    auto& funds = s.w.establishment.agencies[0].funds;
    funds.fill(0);
    funds[0] = 500;
    funds[1] = 200;
    const auto hash = s.stateHash();
    Json finance;
    std::string error;
    CHECK(parseJson(detailJson(s, "finance", 0), finance, error));
    const auto* cash = finance.find("total_cash");
    const auto* earmarked = finance.find("earmarked_funds");
    const auto* balance = finance.find("balance");
    CHECK(cash && earmarked && balance && cash->asDouble() == 600 && earmarked->asDouble() == 700 && balance->asDouble() == -100);
    CHECK(s.stateHash() == hash);
}

void recruitment() {
    Simulation s;
    CHECK(s.create(scenario(), 8).empty());
    s.advanceTo(10 * kDay);
    State& e = s.w.establishment;
    // The Director appoints heads of agencies and nobody below them.
    const Id deputy = s.w.agencies[0].positions[1].holder;
    CHECK(!s.apply(core(CommandType::AppointLeader, 0, 1, deputy)).empty() &&
          !s.apply(core(CommandType::DismissLeader, 0, 2)).empty());
    CHECK(s.w.agencies[0].positions[1].holder == deputy);

    CHECK(s.apply(order(Directive::OpenSearch, 0)).empty());
    CHECK(!s.apply(order(Directive::OpenSearch, 0)).empty());
    const Id q = e.searches.back().id;
    std::set<std::string> sources;
    Id outsider = kNo;
    for (const auto& c : e.searches[0].candidates) {
        sources.insert(c.source);
        CHECK(!c.evidence.empty()); // at least a public record
        if (at(s.w.officials, c.official).person == kNo) outsider = c.official;
    }
    CHECK(sources.size() >= 3 && outsider != kNo);

    // Interviews are limited, references and assessments happen once, and the assessment costs money.
    for (Id topic : {1, 2, 5}) CHECK(s.apply(order(Directive::Interview, q, outsider, topic)).empty());
    CHECK(!s.apply(order(Directive::Interview, q, outsider, 3)).empty());
    CHECK(!s.apply(order(Directive::Interview, q, outsider, 99)).empty() &&
          !s.apply(order(Directive::Interview, q, 9999, 1)).empty());
    CHECK(s.apply(order(Directive::CheckReferences, q, outsider)).empty() &&
          !s.apply(order(Directive::CheckReferences, q, outsider)).empty());
    const double before = s.w.agencies[0].balance;
    CHECK(s.apply(order(Directive::CommissionAssessment, q, outsider)).empty() && s.w.agencies[0].balance < before);

    // Evidence is imperfect, but better evidence is closer to the truth. Averaged over many candidates.
    double interview = 0, assessment = 0;
    int ni = 0, na = 0, flattered = 0;
    Establishment tool(s);
    for (int round = 0; round < 40; ++round) {
        Simulation t;
        CHECK(t.create(scenario(), 100 + static_cast<uint64_t>(round)).empty());
        CHECK(t.apply(order(Directive::OpenSearch, 0)).empty());
        Establishment u(t);
        std::vector<Id> who;
        for (const auto& c : t.w.establishment.searches[0].candidates) who.push_back(c.official);
        for (Id o : who) {
            t.apply(order(Directive::Interview, 0, o, 2));
            t.apply(order(Directive::CommissionAssessment, 0, o));
        }
        for (const auto& c : t.w.establishment.searches[0].candidates)
            for (const auto& v : c.evidence) {
                const double error = v.estimate - u.attribute(v.topic, c.official);
                if (v.kind == EvidenceKind::Interview) interview += std::abs(error), ++ni, flattered += error > 0;
                if (v.kind == EvidenceKind::Assessment) assessment += std::abs(error), ++na;
            }
    }
    CHECK(interview / ni > 1.3 * assessment / na && interview / ni > 0.06);
    CHECK(flattered > 0.55 * ni); // on the whole people present themselves as better than they are

    // No view gives the hidden numbers away.
    for (const std::string& text : {stateJson(s), detailJson(s, "search", q), detailJson(s, "official", outsider),
                                    detailJson(s, "candidates", 0), detailJson(s, "organisation", 0)})
        for (const char* secret :
             {"\"leadership\":", "\"integrity\":", "\"loyalty\":", "\"crisis\":", "\"traits\"", "\"estimate\"", "\"candour\"",
              "\"learned\"", "\"competence\"", "\"preferences\"", "\"spread\""})
            CHECK(text.find(secret) == std::string::npos);

    // Appointing the outsider makes them staff, ends the search, sends the former chief away and costs money and calm.
    const Id former = s.w.agencies[0].positions[0].holder;
    const double calm = e.agencies[0].stability, money = s.w.agencies[0].balance;
    CHECK(s.apply(core(CommandType::AppointLeader, 0, 0, outsider)).empty());
    CHECK(s.w.agencies[0].positions[0].holder == outsider && at(s.w.officials, outsider).person != kNo);
    CHECK(!e.searches[0].open && e.searches[0].appointed == outsider && !at(s.w.officials, former).available);
    CHECK(e.agencies[0].stability < calm - 0.05 && s.w.agencies[0].balance < money - 50000);
    CHECK(e.agencies[0].chiefs.size() == 2 && e.agencies[0].chiefs[0].to == s.w.now);
    CHECK(!s.apply(core(CommandType::AppointLeader, 1, 0, 9999)).empty());

    // A vacancy nobody fills: somebody acts, a search opens by itself, and the post is filled within three months.
    const SimTime vacancy = s.w.now;
    CHECK(s.apply(core(CommandType::DismissLeader, 1, 0)).empty());
    s.advance(8 * kDay);
    CHECK(s.w.agencies[1].positions[0].acting);
    bool searching = false;
    for (const auto& x : e.searches) searching |= x.open && x.agency == 1;
    CHECK(searching);
    s.advance(85 * kDay);
    // Measure time to actually fill the vacancy, not whether the same chief
    // survives until the sampling date. A subsequent departure is a new vacancy.
    const Tenure* appointment = nullptr;
    for (const auto& tenure : e.agencies[1].chiefs)
        if (!tenure.acting && tenure.from >= vacancy && tenure.from - vacancy <= 90 * kDay) {
            appointment = &tenure;
            break;
        }
    CHECK(appointment);
    if (appointment && appointment->to >= 0 && s.w.now - appointment->to >= 8 * kDay) {
        bool renewed = false;
        for (const auto& search : e.searches) renewed |= search.agency == 1 && search.opened >= appointment->to;
        CHECK(renewed);
        std::printf("  chief appointed on day %lld; subsequent departure: %s on day %lld\n",
                    static_cast<long long>(appointment->from / kDay), appointment->why.c_str(),
                    static_cast<long long>(appointment->to / kDay));
    }
    consistent(s);
}

void divisions() {
    Simulation s;
    CHECK(s.create(scenario("metropolitan_region.json"), 12).empty());
    const State& e = s.w.establishment;
    std::set<DivisionKind> kinds;
    for (const auto& d : e.divisions) {
        kinds.insert(d.kind);
        CHECK(d.commander != kNo && !d.members.empty());
        const Capability c = facts(d.kind).needs;
        if (c != Capability::Count) CHECK(at(s.w.agencies, d.agency).can[idx(c)]);
    }
    CHECK(kinds.size() >= 8);
    consistent(s);
    s.advanceTo(120 * kDay);
    consistent(s);

    // Specialist units prefer their own vehicle, and specialist support makes crews more effective.
    Simulation t;
    CHECK(t.create(scenario(), 3).empty());
    t.advanceTo(9 * kHour);
    Establishment tool(t);
    Incident inc;
    inc.type = t.typeIndex("armed_incident");
    const Unit* unit = nullptr;
    for (const auto& u : t.w.units)
        if (u.agency == 0 && !u.crew.empty()) unit = &u;
    CHECK(unit != nullptr);
    if (!unit) return;
    const double with = tool.crewFactor(inc, *unit);
    for (auto& d : t.w.establishment.divisions)
        if (d.kind != DivisionKind::GeneralPatrol) d.readiness = 0;
    CHECK(tool.crewFactor(inc, *unit) < with - 0.1);
}

void equipment() {
    std::set<Category> kinds;
    std::set<std::string> keys, assets;
    std::vector<ItemModel> catalogue = defaultModels();
    for (const auto& m : specialistModels()) catalogue.push_back(m);
    for (const auto& m : catalogue) {
        kinds.insert(m.category);
        CHECK(keys.insert(m.key).second && assets.insert(m.asset).second && !m.maker.empty());
        CHECK(m.cost > 0 && m.upkeep > 0 && m.weight > 0 && m.durability > 0 && m.quality > 0 && m.quality <= 1);
    }
    CHECK(kinds.size() == kCategories);

    // A scenario may change the catalogue.
    Scenario custom = scenario();
    ItemModel m = defaultModels()[0];
    m.cost = 1;
    custom.equipment.push_back(m);
    m.key = "extra_model";
    custom.equipment.push_back(m);
    Simulation c;
    CHECK(c.create(custom, 1).empty() && c.w.establishment.models.size() == defaultModels().size() + 1 &&
          c.w.establishment.models[0].cost == 1);
    custom.equipment[0].quality = 7;
    CHECK(!c.create(custom, 1).empty());

    Simulation s;
    CHECK(s.create(scenario(), 6).empty());
    const State& e = s.w.establishment;
    for (const auto& i : e.items) // rescue services are unarmed
        if (i.agency == 2) CHECK(!isWeapon(at(e.models, i.model).category));
    s.advanceTo(720 * kDay);
    int delivered = 0, late = 0, missing = 0, replaced = 0;
    for (const auto& o : e.orders) {
        CHECK(o.approver != kNo && o.quantity > 0);
        if (o.status == OrderStatus::Delivered) {
            ++delivered;
            CHECK(o.received == o.quantity && o.closed >= o.proposed + 14 * kDay &&
                  std::abs(o.paid - o.quantity * o.unitPrice) < 1);
        }
        late += o.delays > 0;
    }
    for (const auto& i : e.items) missing += i.status == ItemStatus::Missing, replaced += i.replaces != kNo;
    std::printf("  %d orders delivered, %d late, %d items missing, %d replaced\n", delivered, late, missing, replaced);
    CHECK(delivered > 10 && late > 0 && missing > 0 && replaced > 0);
    bool accounted = false;
    for (const auto& x : e.cases) accounted |= x.kind == "missing_equipment";
    CHECK(accounted);
    consistent(s);

    // Without money equipment wears out and shortages follow; nobody conjures replacements.
    // One city says little about it (the gap is 0.09 to 0.19), so the mean of several has to reach the margin, and in each of
    // them the poor agency must be worse off.
    constexpr int kCities = 4;
    std::array<Simulation, 2 * kCities> city;
    const Scenario plan = scenario();
    parallel(2 * kCities, [&](int k) {
        Simulation& x = city[static_cast<size_t>(k)];
        const bool built = x.create(plan, static_cast<uint64_t>(5 + k / 2)).empty();
        if (built && k % 2) x.apply(core(CommandType::SetBudgetShare, 0, kNone, kNone, 0.24));
        if (built) x.advanceTo(720 * kDay);
    });
    const size_t ready = static_cast<size_t>(Measure::Equipment);
    double gap = 0;
    for (size_t k = 0; k < city.size(); k += 2) {
        const Institution &rich = city[k].w.establishment.agencies[0], &poor = city[k + 1].w.establishment.agencies[0];
        CHECK(city[k + 1].w.agencies[0].budgetShare < city[k].w.agencies[0].budgetShare);
        CHECK(poor.scores[ready] < rich.scores[ready] && poor.shortage >= rich.shortage);
        gap += (rich.scores[ready] - poor.scores[ready]) / kCities;
    }
    std::printf("  equipment readiness %.3f higher with the full budget\n", gap);
    CHECK(gap > 0.1);
}

void contacts() {
    using namespace physics;
    CHECK(resolve({0.8, 0.5, 0.0, 1}).harm > resolve({0.8, 0.5, 0.6, 1}).harm &&
          resolve({0.8, 0.9, 0.3, 1}).harm < resolve({0.8, 0.1, 0.3, 1}).harm);
    CHECK(recoveryDays(0.4, true) < recoveryDays(0.4, false) && impactHarm(1, 1, 0) > impactHarm(1, 1, 1));

    // A long lawful assembly never produces a contact; a violent one does.
    Scenario calm = scenario();
    calm.tuning.incidentRate = 0;
    for (auto& t : calm.incidentTypes)
        if (t.lawful) t.escalatesChance = 0;
    Simulation march;
    CHECK(march.create(calm, 2).empty());
    for (int day = 0; day < 40; ++day) {
        march.advance(kDay);
        CHECK(march.apply(core(CommandType::TriggerIncident, march.typeIndex("peaceful_demonstration"), 0, kNone, 1)).empty());
    }
    CHECK(march.w.establishment.encounters.empty());
    Simulation riot;
    CHECK(riot.create(calm, 2).empty());
    for (int day = 0; day < 60; ++day) {
        riot.advance(kDay);
        CHECK(riot.apply(core(CommandType::TriggerIncident, riot.typeIndex(day % 2 ? "armed_incident" : "civil_disturbance"), 0,
                              kNone, 1))
                  .empty());
    }
    CHECK(riot.w.establishment.encounterSeq > 5);
    bool worn = false, tool = false;
    for (const auto& v : riot.w.establishment.encounters) worn |= v.absorbed > 0, tool |= v.tool != "none";
    CHECK(worn && tool);

    // A physics client reports a hit; the core decides the injury, and time heals it.
    Simulation s;
    CHECK(s.create(calm, 2).empty());
    s.advanceTo(kDay);
    CHECK(!s.apply(order(Directive::ReportImpact, 9999, 1, kNone, 0.5)).empty() &&
          !s.apply(order(Directive::ReportImpact, 5, 1, kNone, 2)).empty());
    const Id victim = 20;
    CHECK(s.apply(order(Directive::ReportImpact, victim, 1, kNone, 0.9)).empty());
    CHECK(at(s.w.people, victim).status == PersonStatus::Injured && at(s.w.establishment.members, victim).health < 0.7);
    s.advance(120 * kDay);
    CHECK(at(s.w.people, victim).status != PersonStatus::Injured && at(s.w.establishment.members, victim).health > 0.95);
}

void dissent() {
    Scenario sc = scenario();
    describe(sc, "reformer", 0.6, 0.9);
    Simulation s;
    CHECK(s.create(sc, 14).empty());
    // An inappropriate directive meets a legal objection, which the Director cannot wave away.
    CHECK(s.apply(core(CommandType::SetPolicy, 0, static_cast<Id>(Policy::ForceRestraint), kNone, 0.02)).empty());
    s.advanceTo(31 * kDay);
    const State& e = s.w.establishment;
    Id legal = kNo;
    for (const auto& c : e.concerns)
        if (c.kind == ConcernKind::LegalObjection) legal = c.id;
    CHECK(legal != kNo);
    if (legal != kNo) CHECK(!s.apply(order(Directive::AnswerConcern, legal, 0)).empty());
    s.advance(30 * kDay);
    CHECK(s.w.agencies[0].directive[idx(Policy::ForceRestraint)] >= 0.3);

    // A chief who is ignored and distrusted leaves; one who is heard stays. Eight seeds each.
    std::atomic<int> gone[2] = {0, 0}, raised = 0;
    parallel(16, [&](int run) {
        const int heard = run % 2;
        Simulation t;
        CHECK(t.create(sc, static_cast<uint64_t>(1 + run / 2)).empty());
        const Id chief = t.w.agencies[0].positions[0].holder;
        if (!heard)
            for (int k = 0; k < kPolicyCount; ++k)
                t.apply(core(CommandType::SetPolicy, 0, k, kNone,
                             at(t.w.officials, chief).preferences[static_cast<size_t>(k)] > 0.5 ? 0.21 : 0.95));
        for (int month = 0; month < 18; ++month) {
            t.advance(30 * kDay);
            for (Id c = 0; c < sizeOf(t.w.establishment.concerns); ++c)
                if (at(t.w.establishment.concerns, c).open && at(t.w.establishment.concerns, c).agency == 0)
                    ++raised, t.apply(order(Directive::AnswerConcern, c, heard));
            if (!heard) t.apply(order(Directive::EvaluateChief, 0, kNone, kNone, 0));
        }
        gone[heard] += t.w.agencies[0].positions[0].holder != chief;
    });
    CHECK(raised > 0 && gone[0] >= gone[1] + 3);
}

void character() {
    // Same city, staff, budget and seed; only the chief's way of thinking differs. The decisions must differ, not just the noise.
    std::map<std::string, std::map<Plan, int>> plans;
    const char* schools[] = {"steward", "expansionist", "traditionalist", "reformer"};
    std::vector<std::map<Plan, int>> counted(12);
    parallel(12, [&](int run) {
        Scenario sc = scenario();
        describe(sc, schools[run % 4], 0.6, 0.8);
        Simulation s;
        CHECK(s.create(sc, static_cast<uint64_t>(1 + run / 4)).empty());
        s.advanceTo(400 * kDay);
        for (const auto& d : s.w.establishment.decisions)
            if (d.agency == 0) ++counted[static_cast<size_t>(run)][d.plan];
    });
    for (size_t run = 0; run < counted.size(); ++run)
        for (const auto& [plan, n] : counted[run]) plans[schools[run % 4]][plan] += n;
    CHECK(plans["steward"][Plan::FundMaintenance] > 2 * plans["expansionist"][Plan::FundMaintenance]);
    CHECK(plans["expansionist"][Plan::CreateDivision] > plans["steward"][Plan::CreateDivision]);
    CHECK(plans["expansionist"][Plan::SpecialistEquipment] + plans["expansionist"][Plan::FundEquipment] >
          plans["traditionalist"][Plan::SpecialistEquipment] + plans["traditionalist"][Plan::FundEquipment]);
    CHECK(plans["traditionalist"][Plan::HoldCourse] > plans["reformer"][Plan::HoldCourse]);
    CHECK(plans["reformer"][Plan::IntegrityAudit] > plans["traditionalist"][Plan::IntegrityAudit]);

    // Poor leadership costs money, morale and conduct over a year and a half.
    double good[3] = {0, 0, 0}, bad[3] = {0, 0, 0};
    std::vector<Scores> ends(8);
    parallel(8, [&](int run) {
        const int k = run % 2;
        Scenario sc = scenario();
        describe(sc, "operator", k ? 0.88 : 0.18, k ? 0.92 : 0.45);
        Simulation s;
        CHECK(s.create(sc, static_cast<uint64_t>(1 + run / 2)).empty());
        s.advanceTo(540 * kDay);
        ends[static_cast<size_t>(run)] = s.w.establishment.agencies[0].scores;
    });
    for (size_t run = 0; run < ends.size(); ++run) {
        const Scores& x = ends[run];
        double* sum = run % 2 ? good : bad;
        sum[0] += x[static_cast<size_t>(Measure::Morale)], sum[1] += x[static_cast<size_t>(Measure::Conduct)],
            sum[2] += x[static_cast<size_t>(Measure::Stability)];
    }
    for (int i = 0; i < 3; ++i) CHECK(good[i] > bad[i] + 0.1);

    // A strong commander builds a readier division than a weak one under the same chief.
    double strong = 0, weak = 0, ready[8] = {};
    parallel(8, [&](int run) {
        const int k = run % 2;
        Simulation s;
        CHECK(s.create(scenario(), static_cast<uint64_t>(1 + run / 2)).empty());
        Establishment tool(s);
        for (const auto& d : s.w.establishment.divisions)
            if (d.agency == 0 && d.commander != kNo)
                for (Attribute a : {Attribute::Operational, Attribute::Leadership, Attribute::Crisis})
                    tool.attribute(a, d.commander) = k ? 0.92 : 0.15;
        s.advanceTo(200 * kDay);
        for (const auto& d : s.w.establishment.divisions)
            if (d.agency == 0) ready[run] += d.readiness;
    });
    for (int run = 0; run < 8; ++run) (run % 2 ? strong : weak) += ready[run];
    CHECK(strong > 1.15 * weak);
}

/// An institution run badly for a year and a half, then given a capable chief or left as it is. Everything until then is
/// identical.
void recovery() {
    struct End {
        double dip = 0, conduct = 0, morale = 0, stability = 0;
    };
    std::vector<End> ends(8);
    parallel(8, [&](int run) {
        Scenario sc = scenario();
        describe(sc, "operator", 0.18, 0.4);
        Simulation s;
        CHECK(s.create(sc, static_cast<uint64_t>(1 + run / 2)).empty());
        s.advanceTo(540 * kDay);
        const auto score = [&](Measure m) { return s.w.establishment.agencies[0].scores[static_cast<size_t>(m)]; };
        End& x = ends[static_cast<size_t>(run)];
        if (run % 2) {
            CHECK(s.apply(order(Directive::OpenSearch, 0)).empty());
            s.advance(5 * kDay);
            Establishment tool(s);
            Id best = kNo;
            for (const auto& q : s.w.establishment.searches)
                if (q.open && q.agency == 0)
                    for (const auto& c : q.candidates)
                        if (best == kNo || tool.competence(c.official) > tool.competence(best)) best = c.official;
            CHECK(best != kNo);
            const double before = s.w.establishment.agencies[0].stability;
            CHECK(s.apply(core(CommandType::AppointLeader, 0, 0, best)).empty());
            x.dip = before - s.w.establishment.agencies[0].stability;
            for (Attribute a : {Attribute::Operational, Attribute::Strategy, Attribute::Finance, Attribute::Leadership,
                                Attribute::Crisis, Attribute::Integrity})
                tool.attribute(a, best) = 0.9;
        } else {
            s.advance(5 * kDay);
        }
        s.advanceTo(1080 * kDay);
        x.conduct = score(Measure::Conduct), x.morale = score(Measure::Morale), x.stability = score(Measure::Stability);
        consistent(s);
    });
    double gain = 0;
    for (size_t run = 0; run < ends.size(); ++run) {
        const End& x = ends[run];
        std::printf("  run %zu %s: conduct %.2f morale %.2f stability %.2f\n", run, run % 2 ? "replaced" : "kept", x.conduct,
                    x.morale, x.stability);
        gain += (run % 2 ? 1 : -1) * (x.conduct + x.morale + x.stability);
        if (run % 2) CHECK(x.dip > 0.05); // turnover hurts first
    }
    CHECK(gain / 4 > 0.15); // and pays later
}

/// Chiefs open and close divisions themselves; which of the two depends on who they are and on their money.
void restructuring() {
    std::vector<std::array<int, 2>> n(6);
    parallel(6, [&](int run) {
        const bool steward = run % 2;
        Scenario sc = scenario();
        describe(sc, steward ? "steward" : "expansionist", 0.6, 0.8);
        Simulation s;
        CHECK(s.create(sc, static_cast<uint64_t>(1 + run / 2)).empty());
        if (steward) CHECK(s.apply(core(CommandType::SetBudgetShare, 0, kNone, kNone, 0.26)).empty());
        s.advanceTo(900 * kDay);
        for (const auto& d : s.w.establishment.divisions)
            if (d.agency == 0) {
                auto& x = n[static_cast<size_t>(run)];
                x[0] += d.founded > 0, x[1] += d.status == DivisionStatus::Dissolved;
                if (d.status == DivisionStatus::Dissolved) CHECK(d.members.empty() && !d.history.empty());
            }
        consistent(s);
    });
    int opened[2] = {0, 0}, closed[2] = {0, 0};
    for (size_t run = 0; run < n.size(); ++run) opened[run % 2] += n[run][0], closed[run % 2] += n[run][1];
    std::printf("  expansionist opened %d closed %d; steward on a reduced budget opened %d closed %d\n", opened[0], closed[0],
                opened[1], closed[1]);
    CHECK(opened[0] > opened[1] && closed[1] > closed[0]);
}

/// Unreliable suppliers: orders fail, deposits are lost, the officials who approved them remember, and equipment suffers.
void procurement() {
    // Only outstanding signed invoices count, not proposed, refused or paid orders.
    State ledger;
    Order invoice;
    invoice.agency = 0;
    invoice.quantity = 4;
    invoice.unitPrice = 100;
    invoice.paid = 160;
    invoice.status = OrderStatus::Ordered;
    ledger.orders.push_back(invoice);
    invoice.status = OrderStatus::Delayed;
    ledger.orders.push_back(invoice);
    invoice.status = OrderStatus::Delivered;
    ledger.orders.push_back(invoice);
    invoice.status = OrderStatus::Refused;
    ledger.orders.push_back(invoice);
    invoice.status = OrderStatus::Ordered;
    invoice.agency = 1;
    ledger.orders.push_back(invoice);
    CHECK(equipmentCommitments(ledger, 0) == 480);
    CHECK(equipmentCommitments(ledger, 1) == 240);
    CHECK(equipmentCommitments(ledger, 2) == 0);
    Scenario sc = scenario();
    Simulation probe;
    CHECK(probe.create(sc, 4).empty());
    int failed = 0, remembered = 0;
    std::vector<std::array<double, 3>> ends(4);
    std::vector<std::array<int, 2>> counts(4);
    parallel(4, [&](int run) {
        Simulation s;
        CHECK(s.create(sc, static_cast<uint64_t>(1 + run / 2)).empty());
        if (run % 2)
            for (auto& u : s.w.establishment.suppliers) u.reliability = 0;
        s.advanceTo(360 * kDay);
        const auto i = static_cast<size_t>(run);
        for (const auto& o : s.w.establishment.orders) counts[i][0] += o.status == OrderStatus::Failed;
        for (const auto& o : s.w.officials)
            for (const auto& m : o.memories) counts[i][1] += m.kind == "procurement_failed";
        ends[i][0] = s.w.establishment.agencies[0].scores[static_cast<size_t>(Measure::Equipment)];
        consistent(s);
    });
    for (size_t i : {1U, 3U}) failed += counts[i][0], remembered += counts[i][1];
    std::printf("  failed orders %d, remembered %d, equipment %.2f %.2f against %.2f %.2f\n", failed, remembered, ends[1][0],
                ends[3][0], ends[0][0], ends[2][0]);
    CHECK(failed > counts[0][0] + counts[2][0] && remembered > 0);
    CHECK(ends[1][0] + ends[3][0] < ends[0][0] + ends[2][0]);
}

void autonomy() {
    // Two years with no player at all: replay, save and load agree, and views never change anything.
    Simulation a, b;
    CHECK(a.create(scenario(), 21).empty() && b.create(scenario(), 21).empty());
    a.advanceTo(360 * kDay);
    CHECK(b.apply(order(Directive::OpenSearch, 1)).empty());
    CHECK(a.stateHash() != b.stateHash());
    const std::string text = a.save();
    Simulation c;
    CHECK(c.load(text).empty() && c.save() == text);
    for (Id i = 0; i < 6; ++i)
        for (const char* kind : {"organisation", "results", "search", "division", "officer", "crew", "inventory", "item",
                                 "procurement", "finance", "complaints", "official"}) {
            Json parsed;
            std::string error;
            CHECK(parseJson(detailJson(a, kind, i), parsed, error));
        }
    a.advanceTo(720 * kDay), c.advanceTo(720 * kDay);
    CHECK(a.stateHash() == c.stateHash());
    int plans = 0;
    for (const auto& d : a.w.establishment.decisions) plans += d.plan != Plan::HoldCourse;
    CHECK(plans > 30);
    for (const auto& i : a.w.establishment.agencies) CHECK(i.months.size() == 24 && i.reviews.size() == 2);
    consistent(a);

    // The recorded commands of a game with a player reproduce it exactly, the new commands included.
    Simulation p, q;
    CHECK(p.create(scenario(), 5).empty() && q.create(scenario(), 5).empty());
    p.advanceTo(20 * kDay);
    CHECK(p.apply(order(Directive::OpenSearch, 0)).empty());
    const Id who = p.w.establishment.searches[0].candidates.back().official;
    CHECK(p.apply(order(Directive::Interview, 0, who, 1)).empty());
    p.advance(5 * kDay);
    CHECK(p.apply(core(CommandType::AppointLeader, 0, 0, who)).empty());
    CHECK(p.apply(order(Directive::CommissionReview, 0)).empty());
    p.advance(100 * kDay);
    CHECK(p.apply(order(Directive::EvaluateChief, 0, kNone, kNone, 0.6)).empty());
    p.advance(30 * kDay);
    for (const auto& x : p.w.commands) {
        q.advanceTo(x.t);
        CHECK(q.apply(x).empty());
    }
    q.advanceTo(p.w.now);
    CHECK(p.stateHash() == q.stateHash());
    for (int i = 0; i < static_cast<int>(std::size(kDirectiveNames)); ++i)
        CHECK(commandByName(commandName(static_cast<CommandType>(64 + i))) == static_cast<CommandType>(64 + i));
    CHECK(commandByName("launch_missiles") == CommandType::Count);
}

void migration() {
    // A save written before the establishment existed.
    const std::string old = slurp(savesFolder + "/before_establishment.json");
    CHECK(old.find("\"establishment\"") == std::string::npos && old.size() > 1000);
    Simulation s, t;
    CHECK(s.load(old).empty() && t.load(old).empty());
    CHECK(s.w.establishment.schema == kSchema && !s.w.establishment.divisions.empty() && s.w.establishment.items.size() > 300);
    s.advance(60 * kDay), t.advance(60 * kDay);
    CHECK(s.stateHash() == t.stateHash());
    consistent(s);
}

const std::pair<const char*, std::function<void()>> kGroups[] = {
    {"officials", officials}, {"recruitment", recruitment}, {"divisions", divisions},     {"equipment", equipment},
    {"contacts", contacts},   {"dissent", dissent},         {"character", character},     {"autonomy", autonomy},
    {"migration", migration}, {"recovery", recovery},       {"procurement", procurement}, {"restructuring", restructuring}};
} // namespace

int main(int argc, char** argv) {
    if (argc < 3) return std::printf("usage: metrosim_establishment_tests <data folder> <saves folder> [group]\n"), 2;
    dataFolder = argv[1], savesFolder = argv[2];
    bool ran = false;
    for (const auto& [name, test] : kGroups)
        if (argc < 4 || std::string(argv[3]) == name) std::printf("%s\n", name), test(), ran = true;
    std::printf("%d checks, %d failures\n", checks.load(), failures.load());
    return failures || !ran;
}
